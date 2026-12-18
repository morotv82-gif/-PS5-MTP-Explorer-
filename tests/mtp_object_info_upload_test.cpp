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

    upload.filename = "café.txt";
    assert(build_mtp_object_info_dataset(upload, data).ok());
    assert(data[52] == 9);
    assert(data[59] == 0xe9 && data[60] == 0x00);
    assert(parse_mtp_object_info(data.data(), data.size(), parsed).ok());
    assert(parsed.filename == upload.filename);

    upload.filename = "ملف.txt";
    assert(build_mtp_object_info_dataset(upload, data).ok());
    assert(parse_mtp_object_info(data.data(), data.size(), parsed).ok());
    assert(parsed.filename == upload.filename);

    upload.filename = std::string("photo-") + static_cast<char>(0xf0) +\n        static_cast<char>(0x9f) + static_cast<char>(0x98) + static_cast<char>(0x80) + ".jpg";
    assert(build_mtp_object_info_dataset(upload, data).ok());
    assert(parse_mtp_object_info(data.data(), data.size(), parsed).ok());
    assert(parsed.filename == upload.filename);

    const std::string invalid_names[] = {
        "", "../x", "a/b", "a\\b",
        std::string("bad") + static_cast<char>(0xc0) + static_cast<char>(0xaf),
        std::string("bad") + static_cast<char>(0xed) + static_cast<char>(0xa0) + static_cast<char>(0x80),
        std::string("bad") + static_cast<char>(0xf4) + static_cast<char>(0x90) +
            static_cast<char>(0x80) + static_cast<char>(0x80)
    };
    for (const std::string& name : invalid_names) {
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

    upload.size_bytes = 0;
    upload.association_type = kMtpAssociationGenericFolder;
    assert(build_mtp_object_info_dataset(upload, data).ok());
    assert(data[4] == 0x01 && data[5] == 0x30);
    assert(data[8] == 0 && data[9] == 0 && data[10] == 0 && data[11] == 0);
    assert(data[42] == 0x01 && data[43] == 0x00);
    assert(parse_mtp_object_info(data.data(), data.size(), parsed).ok());
    assert(parsed.object_format == kMtpFormatAssociation);
    assert(parsed.association_type == kMtpAssociationGenericFolder);
    assert(parsed.filename == "ok");

    upload.association_type = 0;
    assert(!build_mtp_object_info_dataset(upload, data).ok());
    return 0;
}
