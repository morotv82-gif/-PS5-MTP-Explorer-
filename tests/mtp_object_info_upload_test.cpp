#include "mtp_explorer/mtp_object_info_upload.hpp"
#include "mtp_explorer/mtp_object_info.hpp"

#include <cassert>
#include <cstdint>
#include <limits>
#include <vector>

using namespace mtp_explorer;

int main() {
    MtpObjectInfoUpload upload{"hello.txt", 1234, 0x55667788, 0x11223344, kMtpFormatUndefined};
    std::vector<std::uint8_t> data;
    assert(build_mtp_object_info_dataset(upload, data).ok());
    assert(data.size() >= 56);
    assert(data[0] == 0x88 && data[1] == 0x77 && data[2] == 0x66 && data[3] == 0x55);
    assert(data[4] == 0x00 && data[5] == 0x30);
    assert(data[8] == 0xd2 && data[9] == 0x04);
    assert(data[38] == 0x44 && data[39] == 0x33 &&
           data[40] == 0x22 && data[41] == 0x11);
    MtpObjectInfo parsed;
    assert(parse_mtp_object_info(data.data(), data.size(), parsed).ok());
    assert(parsed.filename == "hello.txt");
    assert(parsed.compressed_size == 1234);
    assert(parsed.parent_object == 0x11223344);

    upload.filename = "café.txt"; // BMP code point
    assert(build_mtp_object_info_dataset(upload, data).ok());
    assert(data[52] == 9); // 8 UTF-16 units plus terminator; fixed dataset is 52 bytes
    assert(data[59] == 0xe9 && data[60] == 0x00);
    assert(parse_mtp_object_info(data.data(), data.size(), parsed).ok());
    assert(parsed.filename == upload.filename);

    upload.filename = "ملف.txt"; // Arabic BMP characters
    assert(build_mtp_object_info_dataset(upload, data).ok());
    assert(parse_mtp_object_info(data.data(), data.size(), parsed).ok());
    assert(parsed.filename == upload.filename);

    upload.filename = "photo-\xF0\x9F\x98\x80.jpg"; // supplementary code point
    assert(build_mtp_object_info_dataset(upload, data).ok());
    assert(parse_mtp_object_info(data.data(), data.size(), parsed).ok());
    assert(parsed.filename == upload.filename);

    const char* invalid_names[] = {"", "../x", "a/b", "a\\b", "bad\xC0\xAF",
                                   "bad\xED\xA0\x80", "bad\xF4\x90\x80\x80"};
    for (const char* name : invalid_names) {
        upload.filename = name;
        assert(!build_mtp_object_info_dataset(upload, data).ok());
    }
    upload.filename = "valid.bin";
    upload.size_bytes = static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()) + 1;
    assert(!build_mtp_object_info_dataset(upload, data).ok());
    upload.size_bytes = 1;
    upload.filename.assign(255, 'a');
    assert(!build_mtp_object_info_dataset(upload, data).ok());
    upload.filename = "ok";
    upload.object_format = kMtpFormatAssociation;
    assert(!build_mtp_object_info_dataset(upload, data).ok());
    return 0;
}
