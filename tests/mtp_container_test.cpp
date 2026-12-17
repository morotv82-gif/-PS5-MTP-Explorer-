#include "mtp_explorer/mtp_container.hpp"

#include <array>
#include <cassert>
#include <cstdint>

using namespace mtp_explorer;

int main() {
    const MtpContainerHeader expected{
        20, MtpContainerType::Command, 0x1002, 0x12345678u
    };
    std::array<std::uint8_t, 12> bytes{};

    assert(encode_mtp_container_header(expected, bytes.data(), bytes.size()));

    MtpContainerHeader decoded{};
    assert(decode_mtp_container_header(bytes.data(), bytes.size(), decoded));
    assert(decoded.length == expected.length);
    assert(decoded.type == expected.type);
    assert(decoded.code == expected.code);
    assert(decoded.transaction_id == expected.transaction_id);

    // The wire format is little-endian.
    assert(bytes[0] == 20 && bytes[1] == 0 && bytes[2] == 0 && bytes[3] == 0);
    assert(bytes[4] == 1 && bytes[5] == 0);
    assert(bytes[6] == 2 && bytes[7] == 0x10);
    assert(bytes[8] == 0x78 && bytes[11] == 0x12);

    auto malformed = bytes;
    malformed[0] = 11; // A container cannot be shorter than its header.
    assert(!decode_mtp_container_header(malformed.data(), malformed.size(), decoded));

    malformed = bytes;
    malformed[4] = 99; // Unknown container type.
    assert(!decode_mtp_container_header(malformed.data(), malformed.size(), decoded));

    assert(!decode_mtp_container_header(bytes.data(), 11, decoded));
    assert(!decode_mtp_container_header(bytes.data(), bytes.size(), decoded, 16));

    MtpContainerHeader too_large{
        1024u * 1024u + 1u, MtpContainerType::Data, 0x1009, 1
    };
    assert(!encode_mtp_container_header(too_large, bytes.data(), bytes.size()));

    assert(!encode_mtp_container_header(expected, nullptr, bytes.size()));
    return 0;
}
