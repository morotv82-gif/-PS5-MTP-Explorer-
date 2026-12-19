#include "mtp_explorer/mtp_storage_info.hpp"
#include "mtp_explorer/mtp_dataset_reader.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>

namespace mtp_explorer {
namespace {

std::uint16_t read_u16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[1]) << 8);
}

std::uint32_t read_u32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint64_t read_u64(const std::uint8_t* p) noexcept {
    return static_cast<std::uint64_t>(read_u32(p)) |
           (static_cast<std::uint64_t>(read_u32(p + 4)) << 32);
}

Status malformed(const char* message) {
    return Status::failure(ErrorCode::ProtocolError, message);
}

// An MTP string has at most 254 UTF-16 code units before its terminator.
// 1021 bytes safely covers the maximum UTF-8 representation plus NUL.
bool read_mtp_string(const std::uint8_t* data, std::size_t size,
                     std::size_t& offset, std::string& output) {
    char decoded[1021];
    std::size_t decoded_size = 0;
    const MtpDatasetReadResult result = mtp_dataset_read_string_utf8(
        data, size, &offset, decoded, sizeof(decoded), &decoded_size);
    if (result != MtpDatasetReadResult::Ok) return false;
    output.assign(decoded, decoded_size);
    return true;
}

} // namespace

Status parse_mtp_storage_ids(const std::uint8_t* data, std::size_t size,
                             std::vector<std::uint32_t>& storage_ids) {
    constexpr std::uint32_t kMaxStorageIds = 1024;
    if (data == nullptr || size < 4) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "StorageIDs dataset is empty or truncated");
    }

    const std::uint32_t count = read_u32(data);
    if (count > kMaxStorageIds ||
        static_cast<std::size_t>(count) > (size - 4) / 4 ||
        size != 4 + static_cast<std::size_t>(count) * 4) {
        return malformed("Malformed MTP StorageIDs dataset");
    }

    std::vector<std::uint32_t> parsed;
    parsed.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        parsed.push_back(read_u32(data + 4 + static_cast<std::size_t>(i) * 4));
    }
    storage_ids = std::move(parsed);
    return Status::success();
}

Status parse_mtp_storage_info(const std::uint8_t* data, std::size_t size,
                              MtpStorageInfo& storage_info) {
    constexpr std::size_t kFixedSize = 26;
    constexpr std::size_t kMaxDatasetSize = 4096;
    if (data == nullptr || size < kFixedSize + 2 || size > kMaxDatasetSize) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "StorageInfo dataset is empty, truncated, or oversized");
    }

    MtpStorageInfo parsed;
    std::size_t offset = 0;
    parsed.storage_type = read_u16(data + offset); offset += 2;
    parsed.filesystem_type = read_u16(data + offset); offset += 2;
    parsed.access_capability = read_u16(data + offset); offset += 2;
    parsed.max_capacity = read_u64(data + offset); offset += 8;
    parsed.free_space_in_bytes = read_u64(data + offset); offset += 8;
    parsed.free_space_in_objects = read_u32(data + offset); offset += 4;

    if (!read_mtp_string(data, size, offset, parsed.storage_description) ||
        !read_mtp_string(data, size, offset, parsed.volume_identifier) ||
        offset != size) {
        return malformed("Malformed MTP StorageInfo strings or trailing data");
    }

    storage_info = std::move(parsed);
    return Status::success();
}

} // namespace mtp_explorer
