#include "mtp_explorer/mtp_container.hpp"

extern "C" {
#include <ps5/payload_main.h>
}

extern "C" int payload_main(struct payload_args*) {
    using namespace mtp_explorer;

    uint8_t wire[kMtpContainerHeaderSize] = {};
    const MtpContainerHeader expected{
        12, MtpContainerType::Command, 0x1002, 0x12345678u
    };

    if (!encode_mtp_container_header(expected, wire, sizeof(wire))) {
        return -1;
    }

    MtpContainerHeader decoded{};
    if (!decode_mtp_container_header(wire, sizeof(wire), decoded)) {
        return -2;
    }

    if (decoded.length != expected.length ||
        decoded.type != expected.type ||
        decoded.code != expected.code ||
        decoded.transaction_id != expected.transaction_id) {
        return -3;
    }

    return 0;
}
