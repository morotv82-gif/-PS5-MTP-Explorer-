#include "mtp_explorer/mtp_object_info.hpp"
#include "mtp_explorer/mtp_dataset_reader.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>

namespace mtp_explorer {
namespace {
std::uint16_t u16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[1]) << 8);
}
std::uint32_t u32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
        (static_cast<std::uint32_t>(p[1]) << 8) |
        (static_cast<std::uint32_t>(p[2]) << 16) |
        (static_cast<std::uint32_t>(p[3]) << 24);
}

bool mtp_string(const std::uint8_t* data, std::size_t size,
                std::size_t& offset, std::string& result) {
    char decoded[1021];
    std::size_t decoded_size = 0;
    const MtpDatasetReadResult status = mtp_dataset_read_string_utf8(
        data, size, &offset, decoded, sizeof(decoded), &decoded_size);
    if (status != MtpDatasetReadResult::Ok) return false;
    result.assign(decoded, decoded_size);
    return true;
}

Status bad(const char* message) {
    return Status::failure(ErrorCode::ProtocolError, message);
}
} // namespace

Status parse_mtp_object_handles(const std::uint8_t* data, std::size_t size,
                                std::vector<std::uint32_t>& handles) {
    constexpr std::uint32_t kMaxObjectHandles = 65536;
    if (data == nullptr || size < 4)
        return Status::failure(ErrorCode::InvalidArgument, "ObjectHandles dataset is empty or truncated");
    const std::uint32_t count = u32(data);
    if (count > kMaxObjectHandles ||
        static_cast<std::size_t>(count) > (size - 4) / 4 ||
        size != 4 + static_cast<std::size_t>(count) * 4)
        return bad("Malformed MTP ObjectHandles dataset");
    std::vector<std::uint32_t> parsed;
    parsed.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
        parsed.push_back(u32(data + 4 + static_cast<std::size_t>(i) * 4));
    handles = std::move(parsed);
    return Status::success();
}

Status parse_mtp_object_info(const std::uint8_t* data, std::size_t size,
                             MtpObjectInfo& object_info) {
    constexpr std::size_t kFixedFieldsSize = 52;
    constexpr std::size_t kMaxDatasetSize = 16384;
    if (data == nullptr || size < kFixedFieldsSize + 4 || size > kMaxDatasetSize)
        return Status::failure(ErrorCode::InvalidArgument, "ObjectInfo dataset is empty, truncated, or oversized");

    MtpObjectInfo parsed;
    std::size_t o = 0;
    parsed.storage_id = u32(data + o); o += 4;
    parsed.object_format = u16(data + o); o += 2;
    parsed.protection_status = u16(data + o); o += 2;
    parsed.compressed_size = u32(data + o); o += 4;
    parsed.thumbnail_format = u16(data + o); o += 2;
    parsed.thumbnail_compressed_size = u32(data + o); o += 4;
    parsed.thumbnail_width = u32(data + o); o += 4;
    parsed.thumbnail_height = u32(data + o); o += 4;
    parsed.image_width = u32(data + o); o += 4;
    parsed.image_height = u32(data + o); o += 4;
    parsed.image_bit_depth = u32(data + o); o += 4;
    parsed.parent_object = u32(data + o); o += 4;
    parsed.association_type = u16(data + o); o += 2;
    parsed.association_description = u32(data + o); o += 4;
    parsed.sequence_number = u32(data + o); o += 4;

    if (!mtp_string(data, size, o, parsed.filename) ||
        !mtp_string(data, size, o, parsed.date_created) ||
        !mtp_string(data, size, o, parsed.date_modified) ||
        !mtp_string(data, size, o, parsed.keywords) || o != size)
        return bad("Malformed MTP ObjectInfo strings or trailing data");

    object_info = std::move(parsed);
    return Status::success();
}

FileEntry make_mtp_file_entry(const MtpObjectInfo& info,
                              std::uint32_t object_handle) {
    FileEntry entry;
    entry.name = info.filename;
    entry.object_id = std::to_string(object_handle);
    entry.kind = (info.object_format == 0x3001 || info.association_type != 0)
        ? EntryKind::Directory : EntryKind::File;
    entry.size_known = info.compressed_size != 0xffffffffu;
    entry.size_bytes = entry.size_known ? info.compressed_size : 0;
    entry.readable = entry.kind == EntryKind::File;
    entry.writable = false;
    return entry;
}

} // namespace mtp_explorer
