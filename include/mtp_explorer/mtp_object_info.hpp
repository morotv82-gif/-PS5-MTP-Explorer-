#pragma once
#include "mtp_explorer/result.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>
namespace mtp_explorer {
Status parse_mtp_object_handles(const std::uint8_t* data, std::size_t size,
                                std::vector<std::uint32_t>& handles);
} // namespace mtp_explorer
