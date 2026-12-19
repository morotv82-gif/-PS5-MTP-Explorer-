#include "mtp_explorer/mtp_wire_browse.hpp"
#include <cassert>
#include <cstdint>
#include <cstring>

using namespace mtp_explorer;

struct FakeWire {
    uint8_t input[32768]{}; size_t input_size{0}; size_t input_offset{0};
    uint8_t output[512]{}; size_t output_size{0}; size_t max_chunk{7};
};
static void append_container(FakeWire& f, uint32_t length, MtpContainerType type,
                             uint16_t code, uint32_t tx) {
    uint8_t h[kMtpContainerHeaderSize]{};
    assert(encode_mtp_container_header({length,type,code,tx},h,sizeof(h),UINT32_MAX));
    for (uint8_t b:h) f.input[f.input_size++]=b;
}
static void append_response(FakeWire& f,uint32_t tx) {
    append_container(f,12,MtpContainerType::Response,0x2001,tx);
}
static void append_data(FakeWire& f,uint16_t op,uint32_t tx,const uint8_t* p,size_t n) {
    append_container(f,static_cast<uint32_t>(12+n),MtpContainerType::Data,op,tx);
    for(size_t i=0;i<n;++i) f.input[f.input_size++]=p[i];
}
static int fake_read(void* ctx,uint8_t* out,uint32_t cap,uint32_t* actual) {
    auto& f=*static_cast<FakeWire*>(ctx); size_t n=f.input_size-f.input_offset;
    if(n>cap)n=cap; if(n>f.max_chunk)n=f.max_chunk;
    for(size_t i=0;i<n;++i)out[i]=f.input[f.input_offset+i];
    f.input_offset+=n; *actual=static_cast<uint32_t>(n); return 0;
}
static int fake_write(void* ctx,const uint8_t* in,uint32_t size,uint32_t* actual) {
    auto& f=*static_cast<FakeWire*>(ctx); size_t n=size;
    if(n>f.max_chunk)n=f.max_chunk; if(f.output_size+n>sizeof(f.output))return 28;
    for(size_t i=0;i<n;++i)f.output[f.output_size+i]=in[i];
    f.output_size+=n; *actual=static_cast<uint32_t>(n); return 0;
}

int main() {
    const uint8_t ids_wire[]={2,0,0,0, 0x11,0x22,0x33,0x44, 0xaa,0xbb,0xcc,0xdd};
    uint32_t ids[2]={}; size_t count=99;
    assert(mtp_wire_parse_storage_ids(ids_wire,sizeof(ids_wire),ids,2,&count)==MtpDatasetReadResult::Ok);
    assert(count==2 && ids[0]==0x44332211u && ids[1]==0xddccbbaau);
    count=77;
    assert(mtp_wire_parse_storage_ids(ids_wire,sizeof(ids_wire),ids,1,&count)==MtpDatasetReadResult::OutputTooSmall);
    assert(count==77);

    const uint8_t handles_wire[]={2,0,0,0, 1,0,0,0, 2,0,0,0};
    uint32_t handles[2]={};
    assert(mtp_wire_parse_object_handles(handles_wire,sizeof(handles_wire),handles,2,&count)==MtpDatasetReadResult::Ok);
    assert(count==2 && handles[0]==1 && handles[1]==2);

    // StorageInfo: three UINT16, two UINT64, UINT32, then two empty MTP strings.
    const uint8_t storage_wire[]={
        3,0, 2,0, 1,0,
        0x00,0x10,0,0,0,0,0,0,
        0x00,0x08,0,0,0,0,0,0,
        0x34,0x12,0,0,
        0,0
    };
    MtpWireStorageInfo storage{};
    assert(mtp_wire_parse_storage_info(storage_wire,sizeof(storage_wire),&storage)==MtpDatasetReadResult::Ok);
    assert(storage.storage_type==3 && storage.filesystem_type==2 &&
           storage.max_capacity==4096 && storage.free_space_in_bytes==2048 &&
           storage.free_space_in_objects==0x1234);

    // ObjectInfo fixed fields (52 bytes) followed by four empty strings.
    uint8_t object_wire[56]{};
    object_wire[0] = 1;       // StorageID
    object_wire[4] = 0x01;    // Association format
    object_wire[5] = 0x30;
    object_wire[8] = 0x78;    // Compressed size
    object_wire[9] = 0x56;
    object_wire[10] = 0x34;
    object_wire[11] = 0x12;
    // Remaining fixed fields are zero; four zero-length strings follow.
    MtpWireObjectInfo object{};
    assert(mtp_wire_parse_object_info(object_wire,sizeof(object_wire),&object)==MtpDatasetReadResult::Ok);
    assert(object.storage_id==1 && object.object_format==0x3001 &&
           object.compressed_size==0x12345678u);

    const uint8_t malformed[]={1,0,0,0, 1,0};
    count=55;
    assert(mtp_wire_parse_storage_ids(malformed,sizeof(malformed),ids,2,&count)==MtpDatasetReadResult::TruncatedInput);
    assert(count==55);

    // Exercise all four wire browse operations over a short-transfer fake transport.
    {
        FakeWire fake{};
        const uint8_t storage_ids[]={1,0,0,0, 0x44,0x33,0x22,0x11};
        const uint8_t handles_data[]={2,0,0,0, 7,0,0,0, 8,0,0,0};
        append_response(fake,0);
        append_data(fake,0x1004,1,storage_ids,sizeof(storage_ids)); append_response(fake,1);
        append_data(fake,0x1005,2,storage_wire,sizeof(storage_wire)); append_response(fake,2);
        append_data(fake,0x1007,3,handles_data,sizeof(handles_data)); append_response(fake,3);
        append_data(fake,0x1008,4,object_wire,sizeof(object_wire)); append_response(fake,4);
        append_response(fake,5);

        MtpWireSession session{};
        mtp_wire_session_init(&session,{&fake,fake_write,fake_read});
        assert(mtp_wire_session_open(&session).ok());
        uint32_t found_ids[2]{}; size_t found_count=0;
        assert(mtp_wire_get_storage_ids(&session,found_ids,2,&found_count).ok());
        assert(found_count==1 && found_ids[0]==0x11223344u);

        uint8_t dataset[128]{};
        MtpWireDatasetBuffer buffer{dataset,sizeof(dataset),0};
        MtpWireStorageInfo got_storage{};
        assert(mtp_wire_get_storage_info(&session,found_ids[0],&buffer,&got_storage).ok());
        assert(got_storage.max_capacity==4096 && got_storage.free_space_in_bytes==2048);

        uint32_t found_handles[4]{}; found_count=0;
        assert(mtp_wire_get_object_handles(&session,found_ids[0],0,0,found_handles,4,&found_count).ok());
        assert(found_count==2 && found_handles[0]==7 && found_handles[1]==8);

        MtpWireObjectInfo got_object{};
        assert(mtp_wire_get_object_info(&session,found_handles[0],&buffer,&got_object).ok());
        assert(got_object.compressed_size==0x12345678u);
        assert(got_object.filename[0]==0);
        assert(mtp_wire_session_close(&session).ok());
        assert(fake.input_offset==fake.input_size);
    }

    // A 5,000-entry directory exceeds the old 16 KiB scratch dataset buffer.
    // The wire parser must stream handles directly into caller-owned storage.
    {
        FakeWire fake{};
        constexpr size_t kLargeCount = 5000;
        uint8_t payload[4 + kLargeCount * 4]{};
        payload[0] = static_cast<uint8_t>(kLargeCount);
        payload[1] = static_cast<uint8_t>(kLargeCount >> 8);
        payload[2] = static_cast<uint8_t>(kLargeCount >> 16);
        payload[3] = static_cast<uint8_t>(kLargeCount >> 24);
        for (size_t i = 0; i < kLargeCount; ++i) {
            const uint32_t handle = static_cast<uint32_t>(i + 1);
            const size_t offset = 4 + i * 4;
            payload[offset] = static_cast<uint8_t>(handle);
            payload[offset + 1] = static_cast<uint8_t>(handle >> 8);
            payload[offset + 2] = static_cast<uint8_t>(handle >> 16);
            payload[offset + 3] = static_cast<uint8_t>(handle >> 24);
        }
        append_response(fake, 0);
        append_data(fake, 0x1007, 1, payload, sizeof(payload));
        append_response(fake, 1);
        append_response(fake, 2);
        MtpWireSession session{};
        mtp_wire_session_init(&session, {&fake, fake_write, fake_read});
        assert(mtp_wire_session_open(&session).ok());
        uint32_t large_handles[kLargeCount]{};
        uint8_t tiny_scratch[16]{};
        MtpWireDatasetBuffer tiny_buffer{tiny_scratch, sizeof(tiny_scratch), 0};
        size_t large_count = 0;
        assert(mtp_wire_get_object_handles_into(&session, 0x11223344u, 0, 0,
            &tiny_buffer, large_handles, kLargeCount, &large_count).ok());
        assert(large_count == kLargeCount);
        assert(large_handles[0] == 1 && large_handles[kLargeCount - 1] == kLargeCount);
        assert(mtp_wire_session_close(&session).ok());
        assert(fake.input_offset == fake.input_size);
    }

    // Capacity overflow is reported only after draining the data container,
    // preserving synchronization for the next MTP command.
    {
        FakeWire fake{};
        const uint8_t payload[] = {2,0,0,0, 7,0,0,0, 8,0,0,0};
        append_response(fake, 0);
        append_data(fake, 0x1007, 1, payload, sizeof(payload));
        append_response(fake, 1);
        append_response(fake, 2);
        MtpWireSession session{};
        mtp_wire_session_init(&session, {&fake, fake_write, fake_read});
        assert(mtp_wire_session_open(&session).ok());
        uint32_t one_handle[1]{};
        uint8_t scratch[16]{};
        MtpWireDatasetBuffer buffer{scratch, sizeof(scratch), 0};
        size_t found_count = 0;
        const MtpWireStatus too_small = mtp_wire_get_object_handles_into(
            &session, 1, 0, 0, &buffer, one_handle, 1, &found_count);
        assert(!too_small.ok() && too_small.error == MtpWireError::OutputTooSmall);
        assert(!session.poisoned);
        assert(mtp_wire_session_close(&session).ok());
        assert(fake.input_offset == fake.input_size);
    }
    return 0;
}
