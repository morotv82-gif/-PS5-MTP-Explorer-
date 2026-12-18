#pragma once

#include "mtp_explorer/mtp_dataset_reader.hpp"
#include "mtp_explorer/mtp_wire_session.hpp"

#include <stddef.h>
#include <stdint.h>

namespace mtp_explorer {

constexpr size_t kMtpBrowseStringCapacity = 1021;
constexpr size_t kMtpBrowseDatasetCapacity = 16384;

struct MtpWireDatasetBuffer {
    uint8_t* data{nullptr};
    size_t capacity{0};
    size_t size{0};
};

struct MtpWireStorageInfo {
    uint16_t storage_type{0};
    uint16_t filesystem_type{0};
    uint16_t access_capability{0};
    uint64_t max_capacity{0};
    uint64_t free_space_in_bytes{0};
    uint32_t free_space_in_objects{0};
    char storage_description[kMtpBrowseStringCapacity]{};
    char volume_identifier[kMtpBrowseStringCapacity]{};
};

struct MtpWireObjectInfo {
    uint32_t storage_id{0};
    uint16_t object_format{0};
    uint16_t protection_status{0};
    uint32_t compressed_size{0};
    uint16_t thumbnail_format{0};
    uint32_t thumbnail_compressed_size{0};
    uint32_t thumbnail_width{0};
    uint32_t thumbnail_height{0};
    uint32_t image_width{0};
    uint32_t image_height{0};
    uint32_t image_bit_depth{0};
    uint32_t parent_object{0};
    uint16_t association_type{0};
    uint32_t association_description{0};
    uint32_t sequence_number{0};
    char filename[kMtpBrowseStringCapacity]{};
    char date_created[kMtpBrowseStringCapacity]{};
    char date_modified[kMtpBrowseStringCapacity]{};
    char keywords[kMtpBrowseStringCapacity]{};
};

MtpDatasetReadResult mtp_wire_parse_storage_ids(const uint8_t* data, size_t size,
                                                uint32_t* ids, size_t capacity,
                                                size_t* count) noexcept;
MtpDatasetReadResult mtp_wire_parse_object_handles(const uint8_t* data, size_t size,
                                                   uint32_t* handles, size_t capacity,
                                                   size_t* count) noexcept;
MtpDatasetReadResult mtp_wire_parse_storage_info(const uint8_t* data, size_t size,
                                                 MtpWireStorageInfo* output) noexcept;
MtpDatasetReadResult mtp_wire_parse_object_info(const uint8_t* data, size_t size,
                                                MtpWireObjectInfo* output) noexcept;

MtpWireStatus mtp_wire_get_storage_ids(MtpWireSession* session, uint32_t* ids,
                                       size_t capacity, size_t* count) noexcept;
MtpWireStatus mtp_wire_get_storage_info(MtpWireSession* session, uint32_t storage_id,
                                        MtpWireDatasetBuffer* buffer,
                                        MtpWireStorageInfo* output) noexcept;
MtpWireStatus mtp_wire_get_object_handles_into(MtpWireSession* session, uint32_t storage_id,\n                                                uint32_t format, uint32_t association_parent,\n                                                MtpWireDatasetBuffer* buffer, uint32_t* handles,\n                                                size_t capacity, size_t* count) noexcept;\nMtpWireStatus mtp_wire_get_object_handles(MtpWireSession* session, uint32_t storage_id,
                                          uint32_t format, uint32_t association_parent,
                                          uint32_t* handles,
                                          size_t capacity, size_t* count) noexcept;
MtpWireStatus mtp_wire_get_object_info(MtpWireSession* session, uint32_t handle,
                                       MtpWireDatasetBuffer* buffer,
                                       MtpWireObjectInfo* output) noexcept;

} // namespace mtp_explorer
