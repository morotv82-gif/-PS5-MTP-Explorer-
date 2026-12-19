#include "mtp_explorer/mtp_object_info.hpp"
#include <cassert>
#include <cstdint>
#include <vector>
using namespace mtp_explorer;

static void put16(std::vector<std::uint8_t>& v, std::uint16_t n) {
    v.push_back(static_cast<std::uint8_t>(n)); v.push_back(static_cast<std::uint8_t>(n >> 8));
}
static void put32(std::vector<std::uint8_t>& v, std::uint32_t n) {
    for (unsigned i=0;i<4;++i) v.push_back(static_cast<std::uint8_t>(n >> (i*8)));
}
static void str(std::vector<std::uint8_t>& v, const char* s) {
    std::size_t n=0; while(s[n]) ++n;
    v.push_back(static_cast<std::uint8_t>(n+1));
    for(std::size_t i=0;i<n;++i) put16(v,static_cast<std::uint8_t>(s[i]));
    put16(v,0);
}
int main() {
    const std::uint8_t handles_data[] = {3,0,0,0, 1,0,0,0, 0x34,0x12,0,0, 0xff,0xff,0xff,0xff};
    std::vector<std::uint32_t> handles;
    assert(parse_mtp_object_handles(handles_data,sizeof(handles_data),handles).ok());
    assert(handles.size()==3 && handles[1]==0x1234);
    const std::uint8_t bad_handles[]={1,0,0,0,1,0};
    assert(!parse_mtp_object_handles(bad_handles,sizeof(bad_handles),handles).ok());

    std::vector<std::uint8_t> bytes;
    put32(bytes,0x10001); put16(bytes,0x3000); put16(bytes,0);
    put32(bytes,123456); put16(bytes,0); put32(bytes,0);
    put32(bytes,0); put32(bytes,0); put32(bytes,1920); put32(bytes,1080);
    put32(bytes,24); put32(bytes,0); put16(bytes,0); put32(bytes,0); put32(bytes,7);
    str(bytes,"photo.jpg"); str(bytes,"20261218T120000"); str(bytes,""); str(bytes,"");
    // First filename character is U+00E9, encoded as UTF-16LE.
    bytes[53] = 0xe9; bytes[54] = 0;
    MtpObjectInfo info;
    assert(parse_mtp_object_info(bytes.data(),bytes.size(),info).ok());
    assert(info.storage_id==0x10001 && info.object_format==0x3000);
    assert(info.compressed_size==123456 && info.image_width==1920 && info.image_height==1080);
    assert(info.filename=="\xc3\xa9hoto.jpg" && info.date_created=="20261218T120000");
    const FileEntry file_entry = make_mtp_file_entry(info, 77);
    assert(file_entry.name == "\xc3\xa9hoto.jpg" && file_entry.object_id == "77");
    assert(file_entry.kind == EntryKind::File && file_entry.size_known);
    assert(file_entry.size_bytes == 123456 && file_entry.readable && !file_entry.writable);
    auto truncated=bytes; truncated.pop_back();
    assert(!parse_mtp_object_info(truncated.data(),truncated.size(),info).ok());
    auto trailing=bytes; trailing.push_back(0);
    assert(!parse_mtp_object_info(trailing.data(),trailing.size(),info).ok());
    auto invalid=bytes;
    // Replace first filename code unit with an unpaired high surrogate.
    invalid[52+1]=0x00; invalid[52+2]=0xd8;
    assert(!parse_mtp_object_info(invalid.data(),invalid.size(),info).ok());
    std::vector<std::uint8_t> huge(16385,0);
    assert(!parse_mtp_object_info(huge.data(),huge.size(),info).ok());
    return 0;
}
