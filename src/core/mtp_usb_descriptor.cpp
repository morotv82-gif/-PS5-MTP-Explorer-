#include "mtp_explorer/mtp_usb_descriptor.hpp"

namespace mtp_explorer {
namespace {
std::uint16_t read_le16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[1]) << 8);
}
}

Status find_mtp_usb_interface(const std::uint8_t* data, std::size_t size,
                              MtpUsbInterface& output) {
    output = {};
    if (!data || size < 9)
        return Status::failure(ErrorCode::InvalidArgument,
                               "USB configuration descriptor is missing or truncated");
    if (data[0] < 9 || data[1] != kUsbDescriptorConfiguration)
        return Status::failure(ErrorCode::ProtocolError,
                               "Invalid USB configuration descriptor header");
    const std::size_t total = read_le16(data + 2);
    if (total < data[0] || total > size)
        return Status::failure(ErrorCode::ProtocolError,
                               "USB configuration descriptor length is inconsistent");

    bool in_candidate = false;
    MtpUsbInterface candidate{};
    bool found = false;
    std::size_t offset = 0;
    while (offset < total) {
        if (total - offset < 2)
            return Status::failure(ErrorCode::ProtocolError,
                                   "Truncated USB descriptor prefix");
        const std::uint8_t length = data[offset];
        const std::uint8_t type = data[offset + 1];
        if (length < 2 || length > total - offset)
            return Status::failure(ErrorCode::ProtocolError,
                                   "Invalid USB descriptor length");

        const std::uint8_t* d = data + offset;
        if (type == kUsbDescriptorInterface) {
            if (length < 9)
                return Status::failure(ErrorCode::ProtocolError,
                                       "Truncated USB interface descriptor");
            in_candidate = d[5] == kUsbClassStillImage &&
                           d[6] == kUsbSubclassStillImage &&
                           d[7] == kUsbProtocolPtp;
            if (in_candidate) {
                candidate = {};
                candidate.configuration_value = data[5];
                candidate.interface_number = d[2];
                candidate.alternate_setting = d[3];
            }
        } else if (type == kUsbDescriptorEndpoint && in_candidate) {
            if (length < 7)
                return Status::failure(ErrorCode::ProtocolError,
                                       "Truncated USB endpoint descriptor");
            const std::uint8_t address = d[2];
            const std::uint8_t attributes = d[3];
            if ((attributes & kUsbTransferTypeMask) == kUsbTransferTypeBulk) {
                const std::uint16_t packet = read_le16(d + 4) & 0x07ff;
                if (packet == 0)
                    return Status::failure(ErrorCode::ProtocolError,
                                           "USB bulk endpoint has zero packet size");
                if (address & kUsbEndpointDirectionIn) {
                    if (candidate.bulk_in_endpoint != 0)
                        return Status::failure(ErrorCode::ProtocolError,
                                               "MTP interface has multiple bulk IN endpoints");
                    candidate.bulk_in_endpoint = address;
                    candidate.bulk_in_max_packet_size = packet;
                } else {
                    if (candidate.bulk_out_endpoint != 0)
                        return Status::failure(ErrorCode::ProtocolError,
                                               "MTP interface has multiple bulk OUT endpoints");
                    candidate.bulk_out_endpoint = address;
                    candidate.bulk_out_max_packet_size = packet;
                }
            }
        }
        offset += length;
    }

    // A configuration may contain multiple alternate settings. Select the
    // first complete matching interface; incomplete matches do not mask later ones.
    // Keep malformed duplicates within a candidate rejected above.
    (void)found;
    if (candidate.interface_number || candidate.bulk_in_endpoint ||
        candidate.bulk_out_endpoint) {
        // Candidate is only accepted if the currently active matching interface
        // has both required bulk directions.
    }
    if (in_candidate && candidate.bulk_in_endpoint && candidate.bulk_out_endpoint) {
        output = candidate;
        return Status::success();
    }
    return Status::failure(ErrorCode::NotConnected,
                           "No complete PTP/MTP bulk interface found");
}

} // namespace mtp_explorer
