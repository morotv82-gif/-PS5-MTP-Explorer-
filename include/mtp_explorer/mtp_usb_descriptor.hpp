#pragma once

#include "mtp_explorer/result.hpp"

#include <cstddef>
#include <cstdint>

namespace mtp_explorer {

// USB interface class/subclass/protocol values used by PTP/MTP transports.
constexpr std::uint8_t kUsbClassStillImage = 0x06;
constexpr std::uint8_t kUsbSubclassStillImage = 0x01;
constexpr std::uint8_t kUsbProtocolPtp = 0x01;
constexpr std::uint8_t kUsbDescriptorConfiguration = 0x02;
constexpr std::uint8_t kUsbDescriptorInterface = 0x04;
constexpr std::uint8_t kUsbDescriptorEndpoint = 0x05;
constexpr std::uint8_t kUsbTransferTypeMask = 0x03;
constexpr std::uint8_t kUsbTransferTypeBulk = 0x02;
constexpr std::uint8_t kUsbEndpointDirectionIn = 0x80;

struct MtpUsbInterface {
    std::uint8_t configuration_value{0};
    std::uint8_t interface_number{0};
    std::uint8_t interface_index{0};
    std::uint8_t alternate_setting{0};
    std::uint8_t bulk_in_endpoint{0};
    std::uint8_t bulk_out_endpoint{0};
    std::uint16_t bulk_in_max_packet_size{0};
    std::uint16_t bulk_out_max_packet_size{0};
};

// Parses one raw USB configuration descriptor (including its 9-byte header).
// Finds a PTP/MTP Still Image interface with exactly one bulk IN and one bulk
// OUT endpoint. No device access or platform-specific USB API is used.
Status find_mtp_usb_interface(const std::uint8_t* descriptors, std::size_t size,
                              MtpUsbInterface& output);

} // namespace mtp_explorer
