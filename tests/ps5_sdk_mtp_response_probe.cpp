#include "mtp_explorer/mtp_response.hpp"

extern "C" {
#include <ps5/payload_main.h>
}

extern "C" int payload_main(struct payload_args*) {
    const uint8_t header[12] = {
        20, 0, 0, 0, 3, 0, 1, 0x20, 42, 0, 0, 0
    };
    const uint8_t parameters[8] = {
        0x78, 0x56, 0x34, 0x12, 0xef, 0xcd, 0xab, 0x90
    };
    mtp_explorer::MtpResponse response{};
    if (!mtp_explorer::decode_mtp_response(
            header, sizeof(header), parameters, sizeof(parameters),
            42, 1024, response)) {
        return 1;
    }
    if (response.code != 0x2001 || response.transaction_id != 42 ||
        response.parameter_count != 2 ||
        response.parameters[0] != 0x12345678 ||
        response.parameters[1] != 0x90abcdef) {
        return 2;
    }
    return 0;
}
