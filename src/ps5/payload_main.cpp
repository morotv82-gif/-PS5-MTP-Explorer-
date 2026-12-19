#include "mtp_explorer/ps5_ugen_mtp_transport.hpp"

#include <libusb20.h>
#include <libusb20_desc.h>
#include <dev/usb/usb.h>

#include <sys/stat.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

struct NotificationRequest {
    char useless1[45];
    char message[3075];
};

bool has_mtp_bulk_altsetting(const libusb20_interface& iface) {
    const auto& desc = iface.desc;
    if (desc.bInterfaceClass != 0x06 ||
        desc.bInterfaceSubClass != 0x01 ||
        desc.bInterfaceProtocol != 0x01) {
        return false;
    }

    if (desc.bNumEndpoints != iface.num_endpoints ||
        (iface.num_endpoints != 0 && iface.endpoints == nullptr)) {
        return false;
    }

    bool bulk_in = false;
    bool bulk_out = false;
    for (std::uint8_t i = 0; i < iface.num_endpoints; ++i) {
        const auto& endpoint = iface.endpoints[i].desc;
        if ((endpoint.bmAttributes & 0x03) != 0x02 ||
            endpoint.wMaxPacketSize == 0 ||
            (endpoint.bEndpointAddress & 0x0f) == 0 ||
            (endpoint.bEndpointAddress & 0x70) != 0) {
            continue;
        }
        if ((endpoint.bEndpointAddress & 0x80) != 0) {
            bulk_in = true;
        } else {
            bulk_out = true;
        }
    }
    return bulk_in && bulk_out;
}

bool has_mtp_bulk_interface(const libusb20_config& config) {
    if (config.num_interface != 0 && config.interface == nullptr) {
        return false;
    }
    for (std::uint8_t i = 0; i < config.num_interface; ++i) {
        const auto& first = config.interface[i];
        if (has_mtp_bulk_altsetting(first)) {
            return true;
        }
        for (std::uint8_t alt = 0;
             first.altsetting != nullptr && alt < first.num_altsetting;
             ++alt) {
            if (has_mtp_bulk_altsetting(first.altsetting[alt])) {
                return true;
            }
        }
    }
    return false;
}

bool path_exists(const char* path, bool* is_directory = nullptr) {
    struct stat info {};
    if (stat(path, &info) != 0) {
        if (is_directory) {
            *is_directory = false;
        }
        return false;
    }
    if (is_directory) {
        *is_directory = S_ISDIR(info.st_mode);
    }
    return true;
}

}  // namespace

extern "C" int sceKernelSendNotificationRequest(
    int,
    NotificationRequest*,
    std::size_t,
    int);

int main() {
    // Force the transport adapter into the ELF link without opening a device.
    mtp_explorer::Ps5UgenMtpTransport transport_adapter;
    (void)transport_adapter.transport();

    bool usb_dir_is_directory = false;
    const bool usbctl_exists = path_exists("/dev/usbctl");
    const bool usb_dir_exists = path_exists("/dev/usb", &usb_dir_is_directory);
    const bool usbctl_readable = access("/dev/usbctl", R_OK) == 0;
    const bool usb_dir_readable = access("/dev/usb", R_OK | X_OK) == 0;

    std::size_t device_count = 0;
    std::size_t host_device_count = 0;
    std::size_t config_readable_count = 0;
    std::size_t mtp_candidate_count = 0;

    libusb20_backend* backend = nullptr;
    if (usbctl_exists && usb_dir_exists && usb_dir_is_directory &&
        usbctl_readable && usb_dir_readable) {
        backend = libusb20_be_alloc_ugen20();
    }
    if (backend != nullptr) {
        for (libusb20_device* device =
                 libusb20_be_device_foreach(backend, nullptr);
             device != nullptr;
             device = libusb20_be_device_foreach(backend, device)) {
            ++device_count;

            // Enumeration already records the USB mode in libusb20_device.
            // libusb20_dev_get_info() requires an opened device and is not valid
            // on the closed device handles returned by backend enumeration.
            if (libusb20_dev_get_mode(device) != LIBUSB20_MODE_HOST) {
                continue;
            }
            ++host_device_count;

            libusb20_config* config = libusb20_dev_alloc_config(device, 0);
            if (config != nullptr) {
                ++config_readable_count;
                if (has_mtp_bulk_interface(*config)) {
                    ++mtp_candidate_count;
                }
                std::free(config);
            }
        }
        libusb20_be_free(backend);
    }

    NotificationRequest request {};
    std::snprintf(
        request.message,
        sizeof(request.message),
        "PS5 MTP Explorer USB read-only probe\n"
        "/dev/usbctl: %s, readable: %s\n"
        "/dev/usb: %s, directory: %s, readable: %s\n"
        "UGEN devices: %zu, host-mode: %zu\n"
        "Readable configs: %zu, MTP bulk candidates: %zu\n"
        "No interface detach or bulk transfer was attempted.",
        usbctl_exists ? "present" : "missing",
        usbctl_readable ? "yes" : "no",
        usb_dir_exists ? "present" : "missing",
        usb_dir_is_directory ? "yes" : "no",
        usb_dir_readable ? "yes" : "no",
        device_count,
        host_device_count,
        config_readable_count,
        mtp_candidate_count);

    return sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}
