#include "mtp_explorer/mtp_dataset_reader.hpp"

extern "C" {
#include <ps5/payload_main.h>
}

extern "C" int payload_main(struct payload_args*) {
    using namespace mtp_explorer;

    const uint8_t wire[] = {3, 0x3d, 0xd8, 0x00, 0xde, 0x00, 0x00};
    char output[8] = {};
    size_t offset = 0;
    size_t written = 0;
    const MtpDatasetReadResult result = mtp_dataset_read_string_utf8(
        wire, sizeof(wire), &offset, output, sizeof(output), &written);
    if (result != MtpDatasetReadResult::Ok) return -1;
    if (offset != sizeof(wire) || written != 4) return -2;
    if (static_cast<uint8_t>(output[0]) != 0xf0u ||
        static_cast<uint8_t>(output[1]) != 0x9fu ||
        static_cast<uint8_t>(output[2]) != 0x98u ||
        static_cast<uint8_t>(output[3]) != 0x80u ||
        output[4] != '\0') return -3;
    return 0;
}
