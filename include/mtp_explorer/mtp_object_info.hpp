#pragma once
#include "mtp_explorer/result.hpp"
#include "mtp_explorer/file_entry.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mtp_explorer {

struct MtpObjectInfo {
    std::uint32_t storage_id{0};
    std::uint16_t object_format{0};
    std::uint16_t protection_status{0};
    std::uint32_t compressed_size{0};
    std::uint16_t thumbnail_format{0};
    std::uint32_t thumbnail_compressed_size{0};
    std::uint32_t thumbnail_width{0};
    std::uint32_t thumbnail_height{0};
    std::uint32_t image_width{0};
    std::uint32_t image_height{0};
    std::uint32_t image_bit_depth{0};
    std::uint32_t parent_object{0};
    std::uint16_t association_type{0};
    std::uint32_t association_description{0};
    std::uint32_t sequence_number{0};
    std::string filename;
    std::string date_created;
    std::string date_modified;
    std::string keywords;
};

Status parse_mtp_object_handles(const std::uint8_t* data, std::size_t size,
                                std::vector<std::uint32_t>& handles);
Status parse_mtp_object_info(const std::uint8_t* data, std::size_t size,
                             MtpObjectInfo& object_info);
FileEntry make_mtp_file_entry(const MtpObjectInfo& info,
                              std::uint32_t object_handle);

} // namespace mtp_explorer
