#include "mtp_explorer/mtp_wire_browse.hpp"
#include <cassert>
#include <cstdint>
#include <cstring>

using namespace mtp_explorer;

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
    return 0;
}
