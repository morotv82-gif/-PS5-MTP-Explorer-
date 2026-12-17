#pragma once

#include "mtp_explorer/result.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace mtp_explorer {

struct MtpDeviceInfo {
    std::uint16_t standard_version{0};
    std::uint32_t vendor_extension_id{0};
    std::uint16_t vendor_extension_version{0};
    std::string vendor_extension_description;
    std::uint16_t functional_mode{0};
    std::vector<std::uint16_t> operations_supported;
    std::vector<std::uint16_t> events_supported;
    std::vector<std::uint16_t> device_properties_supported;
    std::vector<std::uint16_t> capture_formats;
    std::vector<std::uint16_t> playback_formats;
    std::string manufacturer;
    std::string model;
    std::string device_version;
    std::string serial_number;
};

// Parses the MTP DeviceInfo dataset, excluding its container header.
// All protocol-controlled strings and arrays are length-checked and bounded.
Status parse_mtp_device_info(const std::uint8_t* data, std::size_t size,
                             MtpDeviceInfo& output);

} // namespace mtp_explorer
