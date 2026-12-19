#include "mtp_explorer/mtp_command.hpp"

#include <array>
#include <cassert>
#include <cstdint>

using namespace mtp_explorer;

int main() {
    std::array<std::uint8_t, kMtpMaxCommandSize> wire{};
    const std::uint32_t values[5] = {
        0x12345678, 0x90abcdef, 3, 4, 5
    };
    std::size_t written = 999;

    assert(encode_mtp_command(0x1002, 42, values, 5, 1024,
                              wire.data(), wire.size(), written));
    assert(written == 32);
    assert(wire[0] == 32 && wire[1] == 0);
    assert(wire[4] == 1 && wire[5] == 0);
    assert(wire[6] == 0x02 && wire[7] == 0x10);
    assert(wire[8] == 42 && wire[9] == 0);
    assert(wire[12] == 0x78 && wire[13] == 0x56 &&
           wire[14] == 0x34 && wire[15] == 0x12);

    // Zero-parameter command.
    written = 999;
    assert(encode_mtp_command(0x1003, 43, nullptr, 0, 1024,
                              wire.data(), wire.size(), written));
    assert(written == 12);

    // Failure must preserve both output bytes and output_size.
    wire.fill(0xa5);
    written = 777;
    assert(!encode_mtp_command(0x1002, 42, values, 6, 1024,
                               wire.data(), wire.size(), written));
    assert(written == 777);
    for (std::uint8_t byte : wire) assert(byte == 0xa5);

    assert(!encode_mtp_command(0x1002, 42, nullptr, 1, 1024,
                               wire.data(), wire.size(), written));
    assert(!encode_mtp_command(0x1002, 42, values, 1, 12,
                               wire.data(), wire.size(), written));
    assert(!encode_mtp_command(0x1002, 42, values, 1, 1024,
                               wire.data(), 12, written));
    assert(!encode_mtp_command(0x1002, 42, values, 1, 1024,
                               nullptr, wire.size(), written));
    return 0;
}
