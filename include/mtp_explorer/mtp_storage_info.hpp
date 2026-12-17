#pragma once

#include "mtp_explorer/result.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mtp_explorer {

struct MtpStorageInfo {
    std::uint16_t storage_type{0};
    std::uint16_t filesystem_type{0};
    std::uint16_t access_capability{0};
    std::uint64_t max_capacity{0};
    std::uint64_t free_space_in_bytes{0};
    std::uint32_t free_space_in_objects{0};
    std::string storage_description;
    std::string volume_identifier;
};

// Parses the GetStorageIDs dataset (uint32 count followed by uint32 IDs).
Status parse_mtp_storage_ids(const std::uint8_t* data, std::size_t size,
                             std::vector<std::uint32_t>& storage_ids);

// Parses the PTP/MTP StorageInfo dataset, including bounded UTF-16LE strings.
Status parse_mtp_storage_info(const std::uint8_t* data, std::size_t size,
                             MtpStorageInfo& storage_info);

} // namespace mtp_explorer
