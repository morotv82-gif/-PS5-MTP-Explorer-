#include "mtp_explorer/mtp_storage_info.hpp"

#include <cassert>
#include <cstdint>

using namespace mtp_explorer;

int main() {
    // Fixed fields followed by "Phone" and "Internal" as MTP UTF-16LE strings.
    const std::uint8_t valid[] = {
        3,0, 2,0, 0,0,
        0x00,0x10,0,0,0,0,0,0,
        0x00,0x08,0,0,0,0,0,0,
        0xff,0xff,0xff,0xff,
        6, 0xe9,0, 'h',0, 'o',0, 'n',0, 'e',0, 0,0,
        9, 'I',0, 'n',0, 't',0, 'e',0, 'r',0, 'n',0, 'a',0, 'l',0, 0,0
    };
    MtpStorageInfo info;
    assert(parse_mtp_storage_info(valid, sizeof(valid), info).ok());
    assert(info.storage_type == 3);
    assert(info.filesystem_type == 2);
    assert(info.max_capacity == 4096);
    assert(info.free_space_in_bytes == 2048);
    assert(info.free_space_in_objects == 0xffffffffu);
    assert(info.storage_description == "\xc3\xa9hone");
    assert(info.volume_identifier == "Internal");

    const std::uint8_t truncated[] = {1,0, 2,0, 0,0};
    assert(!parse_mtp_storage_info(truncated, sizeof(truncated), info).ok());

    // Lone high surrogate in the first string.
    std::uint8_t invalid_utf16[32] = {
        1,0, 2,0, 0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,
        2, 0x00,0xd8, 0,0, 0
    };
    assert(!parse_mtp_storage_info(invalid_utf16, sizeof(invalid_utf16), info).ok());

    std::uint8_t trailing[sizeof(valid) + 1] = {};
    for (std::size_t i = 0; i < sizeof(valid); ++i) trailing[i] = valid[i];
    assert(!parse_mtp_storage_info(trailing, sizeof(trailing), info).ok());

    std::uint8_t oversized[4097] = {};
    assert(!parse_mtp_storage_info(oversized, sizeof(oversized), info).ok());
    return 0;
}
