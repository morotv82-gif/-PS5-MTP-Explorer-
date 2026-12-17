#include "mtp_explorer/mtp_storage_info.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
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

bool append_utf8(std::uint32_t cp, std::string& out) {
    if (cp <= 0x7f) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7ff) {
        out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp <= 0x10ffff) {
        out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
        return false;
    }
    return true;
}

// MTP strings use an 8-bit character count including the terminating NUL.
bool read_mtp_string(const std::uint8_t* data, std::size_t size,
                     std::size_t& offset, std::string& output) {
    if (offset >= size) return false;
    const std::uint8_t count = data[offset++];
    if (count == 0) {
        output.clear();
        return true;
    }
    if (count > 255 || static_cast<std::size_t>(count) > (size - offset) / 2) {
        return false;
    }

    const std::size_t units = count;
    const std::size_t end = offset + units * 2;
    std::string decoded;
    decoded.reserve(units * 3);
    for (std::size_t i = 0; i + 1 < units; ++i) {
        const std::uint16_t first = read_u16(data + offset);
        offset += 2;
        std::uint32_t cp = first;
        if (first >= 0xd800 && first <= 0xdbff) {
            if (i + 2 >= units) return false;
            const std::uint16_t second = read_u16(data + offset);
            if (second < 0xdc00 || second > 0xdfff) return false;
            offset += 2;
            ++i;
            cp = 0x10000u +
                 ((static_cast<std::uint32_t>(first) - 0xd800u) << 10) +
                 (static_cast<std::uint32_t>(second) - 0xdc00u);
        } else if (first >= 0xdc00 && first <= 0xdfff) {
            return false;
        }
        if (cp == 0 || !append_utf8(cp, decoded)) return false;
    }
    if (read_u16(data + offset) != 0) return false;
    offset = end;
    output = std::move(decoded);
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
