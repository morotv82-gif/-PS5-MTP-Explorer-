#pragma once

#include "mtp_explorer/result.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace mtp_explorer {

struct DeviceInfo {
    std::string id;          // Provider-owned stable ID for this connection.
    std::string display_name;
    std::uint16_t vendor_id{0};
    std::uint16_t product_id{0};
    bool mtp_candidate{false};
};

class DeviceProvider {
public:
    virtual ~DeviceProvider() = default;

    // Enumerates devices visible to this process. It does not imply MTP support.
    virtual Status enumerate(std::vector<DeviceInfo>& devices) = 0;
};

} // namespace mtp_explorer
