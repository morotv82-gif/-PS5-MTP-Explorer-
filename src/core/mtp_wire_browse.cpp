#include "mtp_explorer/mtp_wire_browse.hpp"

namespace mtp_explorer {
namespace {
constexpr uint16_t kResponseOk = 0x2001;
constexpr uint16_t kGetStorageIDs = 0x1004;
constexpr uint16_t kGetStorageInfo = 0x1005;
constexpr uint16_t kGetObjectHandles = 0x1007;
constexpr uint16_t kGetObjectInfo = 0x1008;

MtpDatasetReadResult read_string(const uint8_t* data, size_t size, size_t* offset,
                                 char* output) noexcept {
    size_t written = 0;
    return mtp_dataset_read_string_utf8(data, size, offset, output,
                                        kMtpBrowseStringCapacity, &written);
}
int collect_dataset(void* opaque, const uint8_t* data, size_t size) {
    auto* buffer = static_cast<MtpWireDatasetBuffer*>(opaque);
    if (!buffer || !buffer->data || buffer->size > buffer->capacity ||
        size > buffer->capacity - buffer->size) return 1;
    for (size_t i = 0; i < size; ++i) buffer->data[buffer->size + i] = data[i];
    buffer->size += size;
    return 0;
}
MtpWireStatus get_dataset(MtpWireSession* session, uint16_t operation,
                          const uint32_t* params, size_t param_count,
                          MtpWireDatasetBuffer* buffer) noexcept {
    if (!session || !buffer || !buffer->data || buffer->capacity == 0)
        return {MtpWireError::InvalidArgument, 0};
    buffer->size = 0;
    MtpWireDataResponse response{};
    MtpWireStatus status = mtp_wire_get_data(session, operation, params, param_count,
                                              collect_dataset, buffer, &response);
    if (!status.ok()) return status;
    if (response.code != kResponseOk) return {MtpWireError::ProtocolError, 0};
    return {};
}
MtpWireStatus parse_failure(MtpDatasetReadResult result) noexcept {\n    return {result == MtpDatasetReadResult::OutputTooSmall ? MtpWireError::OutputTooSmall :\n            MtpWireError::MalformedDataset, 0};\n}
}

MtpDatasetReadResult mtp_wire_parse_storage_ids(const uint8_t* data, size_t size,
                                                uint32_t* ids, size_t capacity,
                                                size_t* count) noexcept {
    if (!data || !ids || !count || size < 4) return MtpDatasetReadResult::InvalidArgument;
    size_t offset = 0; uint32_t n = 0;
    if (mtp_dataset_read_u32(data, size, &offset, &n) != MtpDatasetReadResult::Ok)
        return MtpDatasetReadResult::TruncatedInput;
    if (n > 1024 || size - offset != static_cast<size_t>(n) * 4)
        return MtpDatasetReadResult::TruncatedInput;
    if (n > capacity) return MtpDatasetReadResult::OutputTooSmall;
    for (uint32_t i = 0; i < n; ++i)
        if (mtp_dataset_read_u32(data, size, &offset, &ids[i]) != MtpDatasetReadResult::Ok)
            return MtpDatasetReadResult::TruncatedInput;
    *count = n;
    return MtpDatasetReadResult::Ok;
}

MtpDatasetReadResult mtp_wire_parse_object_handles(const uint8_t* data, size_t size,
                                                   uint32_t* handles, size_t capacity,
                                                   size_t* count) noexcept {
    if (!data || !handles || !count || size < 4) return MtpDatasetReadResult::InvalidArgument;
    size_t offset = 0; uint32_t n = 0;
    if (mtp_dataset_read_u32(data, size, &offset, &n) != MtpDatasetReadResult::Ok)
        return MtpDatasetReadResult::TruncatedInput;
    if (n > 65536 || size - offset != static_cast<size_t>(n) * 4)
        return MtpDatasetReadResult::TruncatedInput;
    if (n > capacity) return MtpDatasetReadResult::OutputTooSmall;
    for (uint32_t i = 0; i < n; ++i)
        if (mtp_dataset_read_u32(data, size, &offset, &handles[i]) != MtpDatasetReadResult::Ok)
            return MtpDatasetReadResult::TruncatedInput;
    *count = n;
    return MtpDatasetReadResult::Ok;
}

MtpDatasetReadResult mtp_wire_parse_storage_info(const uint8_t* data, size_t size,
                                                 MtpWireStorageInfo* output) noexcept {
    if (!data || !output) return MtpDatasetReadResult::InvalidArgument;
    MtpWireStorageInfo parsed{};
    size_t o = 0;
    if (mtp_dataset_read_u16(data,size,&o,&parsed.storage_type)!=MtpDatasetReadResult::Ok ||
        mtp_dataset_read_u16(data,size,&o,&parsed.filesystem_type)!=MtpDatasetReadResult::Ok ||
        mtp_dataset_read_u16(data,size,&o,&parsed.access_capability)!=MtpDatasetReadResult::Ok ||
        mtp_dataset_read_u64(data,size,&o,&parsed.max_capacity)!=MtpDatasetReadResult::Ok ||
        mtp_dataset_read_u64(data,size,&o,&parsed.free_space_in_bytes)!=MtpDatasetReadResult::Ok ||
        mtp_dataset_read_u32(data,size,&o,&parsed.free_space_in_objects)!=MtpDatasetReadResult::Ok)
        return MtpDatasetReadResult::TruncatedInput;
    MtpDatasetReadResult r = read_string(data,size,&o,parsed.storage_description);
    if (r != MtpDatasetReadResult::Ok) return r;
    r = read_string(data,size,&o,parsed.volume_identifier);
    if (r != MtpDatasetReadResult::Ok) return r;
    if (o != size) return MtpDatasetReadResult::TruncatedInput;
    *output = parsed;
    return MtpDatasetReadResult::Ok;
}

MtpDatasetReadResult mtp_wire_parse_object_info(const uint8_t* data, size_t size,
                                                MtpWireObjectInfo* output) noexcept {
    if (!data || !output) return MtpDatasetReadResult::InvalidArgument;
    MtpWireObjectInfo p{}; size_t o = 0;
#define READ16(field) if (mtp_dataset_read_u16(data,size,&o,&p.field)!=MtpDatasetReadResult::Ok) return MtpDatasetReadResult::TruncatedInput
#define READ32(field) if (mtp_dataset_read_u32(data,size,&o,&p.field)!=MtpDatasetReadResult::Ok) return MtpDatasetReadResult::TruncatedInput
    READ32(storage_id); READ16(object_format); READ16(protection_status);
    READ32(compressed_size); READ16(thumbnail_format); READ32(thumbnail_compressed_size);
    READ32(thumbnail_width); READ32(thumbnail_height); READ32(image_width);
    READ32(image_height); READ32(image_bit_depth); READ32(parent_object);
    READ16(association_type); READ32(association_description); READ32(sequence_number);
#undef READ16
#undef READ32
    MtpDatasetReadResult r = read_string(data,size,&o,p.filename); if (r != MtpDatasetReadResult::Ok) return r;
    r = read_string(data,size,&o,p.date_created); if (r != MtpDatasetReadResult::Ok) return r;
    r = read_string(data,size,&o,p.date_modified); if (r != MtpDatasetReadResult::Ok) return r;
    r = read_string(data,size,&o,p.keywords); if (r != MtpDatasetReadResult::Ok) return r;
    if (o != size) return MtpDatasetReadResult::TruncatedInput;
    *output = p;
    return MtpDatasetReadResult::Ok;
}

MtpWireStatus mtp_wire_get_storage_ids(MtpWireSession* s, uint32_t* ids,
                                       size_t cap, size_t* count) noexcept {
    if (!ids || !count) return {MtpWireError::InvalidArgument,0};
    uint8_t raw[kMtpBrowseDatasetCapacity]{}; MtpWireDatasetBuffer b{raw,sizeof(raw),0};
    MtpWireStatus st=get_dataset(s,kGetStorageIDs,nullptr,0,&b); if(!st.ok()) return st;
    const MtpDatasetReadResult parsed=mtp_wire_parse_storage_ids(raw,b.size,ids,cap,count);\n    return parsed==MtpDatasetReadResult::Ok ? MtpWireStatus{} : parse_failure(parsed);
}
MtpWireStatus mtp_wire_get_storage_info(MtpWireSession* s,uint32_t id,
                                        MtpWireDatasetBuffer* b,MtpWireStorageInfo* out) noexcept {
    if(!out) return {MtpWireError::InvalidArgument,0};
    MtpWireStatus st=get_dataset(s,kGetStorageInfo,&id,1,b); if(!st.ok()) return st;
    const MtpDatasetReadResult parsed=mtp_wire_parse_storage_info(b->data,b->size,out);\n    return parsed==MtpDatasetReadResult::Ok ? MtpWireStatus{} : parse_failure(parsed);
}
MtpWireStatus mtp_wire_get_object_handles_into(MtpWireSession* s,uint32_t storage,uint32_t format,
                                                uint32_t association_parent,MtpWireDatasetBuffer* b,
                                                uint32_t* handles,size_t cap,size_t* count) noexcept {
    if(!handles||!count||!b) return {MtpWireError::InvalidArgument,0};
    const uint32_t params[]={storage,format,association_parent};
    MtpWireStatus st=get_dataset(s,kGetObjectHandles,params,3,b); if(!st.ok()) return st;
    const MtpDatasetReadResult parsed=mtp_wire_parse_object_handles(b->data,b->size,handles,cap,count);
    return parsed==MtpDatasetReadResult::Ok ? MtpWireStatus{} : parse_failure(parsed);
}
MtpWireStatus mtp_wire_get_object_handles(MtpWireSession* s,uint32_t storage,uint32_t format,
                                          uint32_t association_parent,uint32_t* handles,
                                          size_t cap,size_t* count) noexcept {
    uint8_t raw[kMtpBrowseDatasetCapacity]{}; MtpWireDatasetBuffer b{raw,sizeof(raw),0};
    return mtp_wire_get_object_handles_into(s,storage,format,association_parent,&b,handles,cap,count);
}
MtpWireStatus mtp_wire_get_object_info(MtpWireSession* s,uint32_t handle,
                                       MtpWireDatasetBuffer* b,MtpWireObjectInfo* out) noexcept {
    if(!out) return {MtpWireError::InvalidArgument,0};
    MtpWireStatus st=get_dataset(s,kGetObjectInfo,&handle,1,b); if(!st.ok()) return st;
    const MtpDatasetReadResult parsed=mtp_wire_parse_object_info(b->data,b->size,out);\n    return parsed==MtpDatasetReadResult::Ok ? MtpWireStatus{} : parse_failure(parsed);
}
} // namespace mtp_explorer
