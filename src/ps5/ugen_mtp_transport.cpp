#include "mtp_explorer/ps5_ugen_mtp_transport.hpp"

#include <libusb20.h>
#include <libusb20_desc.h>
#include <dev/usb/usb.h>
#include <dev/usb/usb_ioctl.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace mtp_explorer {
namespace {

constexpr std::uint32_t kBulkTransferBufferSize = 16U * 1024U;
constexpr std::uint32_t kBulkTransferTimeoutMs = 10000U;
constexpr std::uint16_t kTransferCount = 2;

struct MtpEndpoints {
    std::uint8_t interface_number{0};
    std::uint8_t alternate_setting{0};
    std::uint8_t bulk_in{0};
    std::uint8_t bulk_out{0};
};

Status map_transfer_status(std::uint8_t status, const char* operation) {
    switch (status) {
        case LIBUSB20_TRANSFER_TIMED_OUT:
            return Status::failure(ErrorCode::Timeout,
                                   std::string(operation) + ": USB transfer timed out");
        case LIBUSB20_TRANSFER_NO_DEVICE:
            return Status::failure(ErrorCode::NotConnected,
                                   std::string(operation) + ": USB device disconnected");
        case LIBUSB20_TRANSFER_CANCELLED:
            return Status::failure(ErrorCode::Cancelled,
                                   std::string(operation) + ": USB transfer cancelled");
        case LIBUSB20_TRANSFER_STALL:
            return Status::failure(ErrorCode::IoError,
                                   std::string(operation) + ": USB endpoint stalled");
        case LIBUSB20_TRANSFER_OVERFLOW:
            return Status::failure(ErrorCode::IoError,
                                   std::string(operation) + ": USB transfer overflow");
        default:
            return Status::failure(ErrorCode::IoError,
                                   std::string(operation) + ": UGEN transfer failed");
    }
}

bool inspect_altsetting(const libusb20_interface& iface, MtpEndpoints& result) {
    const auto& desc = iface.desc;
    if (desc.bInterfaceClass != UICLASS_IMAGE ||
        desc.bInterfaceSubClass != UISUBCLASS_SIC ||
        desc.bInterfaceProtocol != 0x01) {
        return false;
    }

    if (iface.desc.bNumEndpoints != iface.num_endpoints ||
        (iface.num_endpoints != 0 && iface.endpoints == nullptr)) {
        return false;
    }

    bool found_in = false;
    bool found_out = false;
    std::uint8_t bulk_in = 0;
    std::uint8_t bulk_out = 0;

    for (std::uint8_t i = 0; i < iface.num_endpoints; ++i) {
        const auto& endpoint = iface.endpoints[i].desc;
        if ((endpoint.bmAttributes & UE_XFERTYPE) != UE_BULK ||
            endpoint.wMaxPacketSize == 0 ||
            (endpoint.bEndpointAddress & UE_ADDR) == 0 ||
            (endpoint.bEndpointAddress & 0x70) != 0) {
            continue;
        }
        if ((endpoint.bEndpointAddress & UE_DIR_IN) != 0) {
            if (!found_in) {
                bulk_in = endpoint.bEndpointAddress;
                found_in = true;
            }
        } else if (!found_out) {
            bulk_out = endpoint.bEndpointAddress;
            found_out = true;
        }
    }

    if (!found_in || !found_out) {
        return false;
    }

    result.interface_number = desc.bInterfaceNumber;
    result.alternate_setting = desc.bAlternateSetting;
    result.bulk_in = bulk_in;
    result.bulk_out = bulk_out;
    return true;
}

bool find_mtp_endpoints(libusb20_device* device, MtpEndpoints& result) {
    const auto* device_desc = libusb20_dev_get_device_desc(device);
    if (device_desc == nullptr || device_desc->bNumConfigurations == 0) {
        return false;
    }

    const std::uint8_t active_config = libusb20_dev_get_config_index(device);
    if (active_config == 0xFF || active_config >= device_desc->bNumConfigurations) {
        return false;
    }

    libusb20_config* config = libusb20_dev_alloc_config(device, active_config);
    if (config == nullptr) {
        return false;
    }

    bool found = false;
    if (config->num_interface != 0 && config->interface == nullptr) {
        std::free(config);
        return false;
    }
    for (std::uint8_t i = 0; i < config->num_interface && !found; ++i) {
        const auto& first = config->interface[i];
        found = inspect_altsetting(first, result);

        for (std::uint8_t alt = 0;
             first.altsetting != nullptr && alt < first.num_altsetting && !found;
             ++alt) {
            found = inspect_altsetting(first.altsetting[alt], result);
        }
    }

    std::free(config);
    return found;
}

}  // namespace

struct Ps5UgenMtpTransport::Impl {
    libusb20_backend* backend{nullptr};
    libusb20_device* device{nullptr};
    libusb20_transfer* bulk_in{nullptr};
    libusb20_transfer* bulk_out{nullptr};
    bool bulk_in_open{false};
    bool bulk_out_open{false};
    bool device_open{false};
};

Ps5UgenMtpTransport::Ps5UgenMtpTransport()
    : impl_(new Impl()) {}

Ps5UgenMtpTransport::~Ps5UgenMtpTransport() {
    close();
}

Status Ps5UgenMtpTransport::open_first_mtp_device() {
    close();

    impl_->backend = libusb20_be_alloc_ugen20();
    if (impl_->backend == nullptr) {
        return Status::failure(ErrorCode::IoError,
                               "Unable to allocate the FreeBSD UGEN USB backend");
    }

    for (libusb20_device* candidate =
             libusb20_be_device_foreach(impl_->backend, nullptr);
         candidate != nullptr;
         candidate = libusb20_be_device_foreach(impl_->backend, candidate)) {
        // Backend enumeration records the mode before closing the device node.
        // libusb20_dev_get_info() requires an opened handle, so use the cached mode.
        if (libusb20_dev_get_mode(candidate) != LIBUSB20_MODE_HOST) {
            continue;
        }

        MtpEndpoints endpoints;
        if (!find_mtp_endpoints(candidate, endpoints)) {
            continue;
        }

        int error = libusb20_dev_open(candidate, kTransferCount);
        if (error != 0) {
            continue;
        }
        impl_->device = candidate;
        impl_->device_open = true;

        if (endpoints.alternate_setting != 0) {
            error = libusb20_dev_set_alt_index(
                candidate, endpoints.interface_number, endpoints.alternate_setting);
            if (error != 0) {
                close();
                return Status::failure(
                    ErrorCode::IoError,
                    "Unable to select the MTP interface alternate setting");
            }
        }

        impl_->bulk_in = libusb20_tr_get_pointer(candidate, 0);
        impl_->bulk_out = libusb20_tr_get_pointer(candidate, 1);
        if (impl_->bulk_in == nullptr || impl_->bulk_out == nullptr) {
            close();
            return Status::failure(ErrorCode::IoError,
                                   "UGEN did not allocate both bulk transfers");
        }

        error = libusb20_tr_open(
            impl_->bulk_in, kBulkTransferBufferSize, 1, endpoints.bulk_in);
        if (error != 0) {
            close();
            return Status::failure(ErrorCode::IoError,
                                   "Unable to open the MTP bulk-IN endpoint");
        }
        impl_->bulk_in_open = true;

        error = libusb20_tr_open(
            impl_->bulk_out, kBulkTransferBufferSize, 1, endpoints.bulk_out);
        if (error != 0) {
            close();
            return Status::failure(ErrorCode::IoError,
                                   "Unable to open the MTP bulk-OUT endpoint");
        }
        impl_->bulk_out_open = true;
        return Status::success();
    }

    close();
    return Status::failure(
        ErrorCode::NotFound,
        "No accessible host-mode USB device with a Still Image/MTP bulk interface was found");
}

void Ps5UgenMtpTransport::close() noexcept {
    if (!impl_) {
        return;
    }

    if (impl_->bulk_out_open && impl_->bulk_out != nullptr) {
        (void)libusb20_tr_close(impl_->bulk_out);
    }
    impl_->bulk_out_open = false;
    impl_->bulk_out = nullptr;

    if (impl_->bulk_in_open && impl_->bulk_in != nullptr) {
        (void)libusb20_tr_close(impl_->bulk_in);
    }
    impl_->bulk_in_open = false;
    impl_->bulk_in = nullptr;

    if (impl_->device_open && impl_->device != nullptr) {
        (void)libusb20_dev_close(impl_->device);
    }
    impl_->device_open = false;
    impl_->device = nullptr;

    if (impl_->backend != nullptr) {
        libusb20_be_free(impl_->backend);
    }
    impl_->backend = nullptr;
}

MtpTransport Ps5UgenMtpTransport::transport() noexcept {
    return {this, &Ps5UgenMtpTransport::bulk_write_callback,
            &Ps5UgenMtpTransport::bulk_read_callback};
}

bool Ps5UgenMtpTransport::is_open() const noexcept {
    return impl_ && impl_->device_open && impl_->bulk_in_open && impl_->bulk_out_open;
}

Status Ps5UgenMtpTransport::bulk_write_callback(
    void* context, const std::uint8_t* data, std::size_t size,
    std::size_t& transferred) {
    transferred = 0;
    auto* self = static_cast<Ps5UgenMtpTransport*>(context);
    if (self == nullptr || !self->is_open() || (data == nullptr && size != 0)) {
        return Status::failure(ErrorCode::NotConnected,
                               "MTP bulk-OUT transport is not open");
    }
    if (size == 0) {
        return Status::success();
    }
    if (size > std::numeric_limits<std::uint32_t>::max()) {
        return Status::failure(ErrorCode::ResourceLimit,
                               "MTP bulk-OUT request exceeds the UGEN length limit");
    }

    std::uint32_t actual = 0;
    const auto result = libusb20_tr_bulk_intr_sync(
        self->impl_->bulk_out, const_cast<std::uint8_t*>(data),
        static_cast<std::uint32_t>(size), &actual, kBulkTransferTimeoutMs);
    transferred = actual;
    if (result != LIBUSB20_TRANSFER_COMPLETED) {
        return map_transfer_status(result, "MTP bulk-OUT");
    }
    return Status::success();
}

Status Ps5UgenMtpTransport::bulk_read_callback(
    void* context, std::uint8_t* data, std::size_t size,
    std::size_t& transferred) {
    transferred = 0;
    auto* self = static_cast<Ps5UgenMtpTransport*>(context);
    if (self == nullptr || !self->is_open() || (data == nullptr && size != 0)) {
        return Status::failure(ErrorCode::NotConnected,
                               "MTP bulk-IN transport is not open");
    }
    if (size == 0) {
        return Status::success();
    }
    if (size > std::numeric_limits<std::uint32_t>::max()) {
        return Status::failure(ErrorCode::ResourceLimit,
                               "MTP bulk-IN request exceeds the UGEN length limit");
    }

    std::uint32_t actual = 0;
    const auto result = libusb20_tr_bulk_intr_sync(
        self->impl_->bulk_in, data, static_cast<std::uint32_t>(size),
        &actual, kBulkTransferTimeoutMs);
    transferred = actual;
    if (result != LIBUSB20_TRANSFER_COMPLETED) {
        return map_transfer_status(result, "MTP bulk-IN");
    }
    return Status::success();
}

}  // namespace mtp_explorer
