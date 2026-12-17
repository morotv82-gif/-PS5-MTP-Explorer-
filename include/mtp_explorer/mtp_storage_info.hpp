#pragma once

#include "mtp_explorer/result.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mtp_explorer {

// Parses the GetStorageIDs dataset (uint32 count followed by uint32 IDs).
Status parse_mtp_storage_ids(const std::uint8_t* data, std::size_t size,
                             std::vector<std::uint32_t>& storage_ids);

} // namespace mtp_explorer
