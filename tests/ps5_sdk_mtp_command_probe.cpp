#include "mtp_explorer/mtp_command.hpp"

extern "C" {
#include <ps5/payload_main.h>
}

extern "C" int payload_main(struct payload_args*) {
    const uint32_t parameters[2] = {0x12345678, 0x90abcdef};
    uint8_t wire[20] = {};
    size_t written = 0;
    if (!mtp_explorer::encode_mtp_command(
            0x1002, 42, parameters, 2, 1024,
            wire, sizeof(wire), written)) return 1;
    if (written != 20 || wire[0] != 20 || wire[4] != 1 ||
        wire[6] != 0x02 || wire[7] != 0x10 ||
        wire[12] != 0x78 || wire[15] != 0x12 ||
        wire[16] != 0xef || wire[19] != 0x90) return 2;
    return 0;
}
