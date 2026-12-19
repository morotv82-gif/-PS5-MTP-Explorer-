#include "mtp_explorer/mtp_usb_descriptor.hpp"

namespace mtp_explorer {
namespace {

constexpr std::uint8_t kDescriptorConfiguration = 0x02;
constexpr std::uint8_t kDescriptorInterface = 0x04;
constexpr std::uint8_t kDescriptorEndpoint = 0x05;
constexpr std::uint8_t kTransferTypeMask = 0x03;
constexpr std::uint8_t kTransferTypeBulk = 0x02;
constexpr std::uint8_t kTransferTypeInterrupt = 0x03;
constexpr std::uint8_t kDirectionIn = 0x80;

std::uint16_t read_u16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[1]) << 8);
}

struct Candidate {
    bool mtp{false};
    MtpUsbInterface value{};
};

bool complete(const Candidate& c) {
    return c.mtp && c.value.bulk_in_endpoint != 0 &&
           c.value.bulk_out_endpoint != 0 &&
           c.value.bulk_in_max_packet_size != 0 &&
           c.value.bulk_out_max_packet_size != 0;
}

} // namespace

Status find_mtp_usb_interface(const std::uint8_t* data,
                              std::size_t size,
                              MtpUsbInterface& result) {
    result = {};
    if (data == nullptr || size < 9) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "USB configuration descriptor is missing or truncated");
    }
    if (data[0] < 9 || data[1] != kDescriptorConfiguration) {
        return Status::failure(ErrorCode::ProtocolError,
                               "Invalid USB configuration descriptor header");
    }

    const std::size_t total_length = read_u16(data + 2);
    if (total_length < data[0] || total_length > size) {
        return Status::failure(ErrorCode::ProtocolError,
                               "USB configuration total length is out of bounds");
    }

    Candidate current;
    bool saw_mtp_interface = false;
    std::size_t offset = data[0];

    while (offset < total_length) {
        if (total_length - offset < 2) {
            return Status::failure(ErrorCode::ProtocolError,
                                   "Truncated USB descriptor header");
        }
        const std::uint8_t length = data[offset];
        const std::uint8_t type = data[offset + 1];
        if (length < 2 || length > total_length - offset) {
            return Status::failure(ErrorCode::ProtocolError,
                                   "USB descriptor length is invalid");
        }

        if (type == kDescriptorInterface) {
            if (complete(current)) {
                result = current.value;
                return Status::success();
            }
            if (length < 9) {
                return Status::failure(ErrorCode::ProtocolError,
                                       "USB interface descriptor is truncated");
            }
            current = {};
            current.value.interface_number = data[offset + 2];
            current.value.alternate_setting = data[offset + 3];
            current.mtp = data[offset + 5] == 0x06 &&
                          data[offset + 6] == 0x01 &&
                          data[offset + 7] == 0x01;
            saw_mtp_interface = saw_mtp_interface || current.mtp;
        } else if (type == kDescriptorEndpoint && current.mtp) {
            if (length < 7) {
                return Status::failure(ErrorCode::ProtocolError,
                                       "USB endpoint descriptor is truncated");
            }
            const std::uint8_t address = data[offset + 2];
            const std::uint8_t endpoint_number = address & 0x0f;
            const std::uint8_t direction = address & kDirectionIn;
            const std::uint8_t transfer_type = data[offset + 3] & kTransferTypeMask;
            const std::uint16_t max_packet = read_u16(data + offset + 4) & 0x07ff;

            if (endpoint_number != 0 && transfer_type == kTransferTypeBulk &&
                max_packet != 0) {
                if (direction == kDirectionIn &&
                    current.value.bulk_in_endpoint == 0) {
                    current.value.bulk_in_endpoint = address;
                    current.value.bulk_in_max_packet_size = max_packet;
                } else if (direction == 0 &&
                           current.value.bulk_out_endpoint == 0) {
                    current.value.bulk_out_endpoint = address;
                    current.value.bulk_out_max_packet_size = max_packet;
                }
            } else if (endpoint_number != 0 &&
                       transfer_type == kTransferTypeInterrupt &&
                       direction == kDirectionIn &&
                       current.value.interrupt_in_endpoint == 0) {
                current.value.interrupt_in_endpoint = address;
            }
        }

        offset += length;
    }

    if (complete(current)) {
        result = current.value;
        return Status::success();
    }
    return Status::failure(
        saw_mtp_interface ? ErrorCode::NotImplemented : ErrorCode::NotImplemented,
        saw_mtp_interface
            ? "MTP interface found, but no alternate setting has a bulk IN/OUT pair"
            : "No supported MTP/PTP USB interface was found");
}

} // namespace mtp_explorer
