#pragma once

#include "mtp_explorer/result.hpp"

#include <cstddef>
#include <cstdint>

namespace mtp_explorer {

struct MtpUsbInterface {
    std::uint8_t interface_number{0};
    std::uint8_t alternate_setting{0};
    std::uint8_t bulk_in_endpoint{0};
    std::uint8_t bulk_out_endpoint{0};
    std::uint8_t interrupt_in_endpoint{0};
    std::uint16_t bulk_in_max_packet_size{0};
    std::uint16_t bulk_out_max_packet_size{0};
};

// Parses a USB configuration descriptor and selects an MTP/PTP Still Image
// interface (class 0x06, subclass 0x01, protocol 0x01) with bulk IN and OUT.
Status find_mtp_usb_interface(const std::uint8_t* data,
                              std::size_t size,
                              MtpUsbInterface& result);

} // namespace mtp_explorer
