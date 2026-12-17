#include "mtp_explorer/mtp_storage_info.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace mtp_explorer {

Status parse_mtp_storage_ids(const std::uint8_t* data, std::size_t size,
                             std::vector<std::uint32_t>& storage_ids) {
    constexpr std::uint32_t kMaxStorageIds = 1024;
    if (data == nullptr || size < 4) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "StorageIDs dataset is empty or truncated");
    }

    const std::uint32_t count =
        static_cast<std::uint32_t>(data[0]) |
        (static_cast<std::uint32_t>(data[1]) << 8) |
        (static_cast<std::uint32_t>(data[2]) << 16) |
        (static_cast<std::uint32_t>(data[3]) << 24);

    if (count > kMaxStorageIds ||
        static_cast<std::size_t>(count) > (size - 4) / 4 ||
        size != 4 + static_cast<std::size_t>(count) * 4) {
        return Status::failure(ErrorCode::ProtocolError,
                               "Malformed MTP StorageIDs dataset");
    }

    std::vector<std::uint32_t> parsed;
    parsed.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t offset = 4 + static_cast<std::size_t>(i) * 4;
        const std::uint32_t id =
            static_cast<std::uint32_t>(data[offset]) |
            (static_cast<std::uint32_t>(data[offset + 1]) << 8) |
            (static_cast<std::uint32_t>(data[offset + 2]) << 16) |
            (static_cast<std::uint32_t>(data[offset + 3]) << 24);
        parsed.push_back(id);
    }

    storage_ids = std::move(parsed);
    return Status::success();
}

} // namespace mtp_explorer
