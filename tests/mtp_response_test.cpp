#include "mtp_explorer/mtp_response.hpp"

#include <array>
#include <cassert>
#include <cstdint>

using namespace mtp_explorer;

static std::array<std::uint8_t, 12> response_header(
    std::uint32_t length, std::uint16_t code, std::uint32_t tx) {
    return {{
        static_cast<std::uint8_t>(length),
        static_cast<std::uint8_t>(length >> 8),
        static_cast<std::uint8_t>(length >> 16),
        static_cast<std::uint8_t>(length >> 24),
        3, 0,
        static_cast<std::uint8_t>(code),
        static_cast<std::uint8_t>(code >> 8),
        static_cast<std::uint8_t>(tx),
        static_cast<std::uint8_t>(tx >> 8),
        static_cast<std::uint8_t>(tx >> 16),
        static_cast<std::uint8_t>(tx >> 24)
    }};
}

int main() {
    MtpResponse decoded{};
    auto header = response_header(20, 0x2001, 42);
    const std::array<std::uint8_t, 8> parameters{
        0x78, 0x56, 0x34, 0x12, 0xef, 0xcd, 0xab, 0x90
    };

    assert(decode_mtp_response(header.data(), header.size(),
                               parameters.data(), parameters.size(),
                               42, 1024, decoded));
    assert(decoded.code == 0x2001);
    assert(decoded.transaction_id == 42);
    assert(decoded.parameter_count == 2);
    assert(decoded.parameters[0] == 0x12345678);
    assert(decoded.parameters[1] == 0x90abcdef);

    // Zero-parameter response accepts a null parameter pointer.
    header = response_header(12, 0x2001, 7);
    assert(decode_mtp_response(header.data(), header.size(), nullptr, 0,
                               7, 1024, decoded));
    assert(decoded.parameter_count == 0);

    // Output must remain unchanged for malformed or mismatched responses.
    MtpResponse sentinel{};
    sentinel.code = 0x7777;
    sentinel.transaction_id = 99;
    sentinel.parameters[0] = 0xabcdef01;
    sentinel.parameter_count = 1;
    decoded = sentinel;

    assert(!decode_mtp_response(header.data(), header.size(), nullptr, 0,
                                8, 1024, decoded));
    assert(decoded.code == sentinel.code);
    assert(decoded.transaction_id == sentinel.transaction_id);
    assert(decoded.parameters[0] == sentinel.parameters[0]);
    assert(decoded.parameter_count == sentinel.parameter_count);

    assert(!decode_mtp_response(header.data(), header.size(), parameters.data(),
                                parameters.size(), 7, 1024, decoded));
    auto wrong_type = header;
    wrong_type[4] = 2;
    assert(!decode_mtp_response(wrong_type.data(), wrong_type.size(), nullptr, 0,
                                7, 1024, decoded));

    auto too_many = response_header(36, 0x2001, 7);
    std::array<std::uint8_t, 24> six_parameters{};
    assert(!decode_mtp_response(too_many.data(), too_many.size(),
                                six_parameters.data(), six_parameters.size(),
                                7, 1024, decoded));

    auto unaligned = response_header(13, 0x2001, 7);
    assert(!decode_mtp_response(unaligned.data(), unaligned.size(), nullptr, 0,
                                7, 1024, decoded));

    assert(!decode_mtp_response(nullptr, 12, nullptr, 0, 7, 1024, decoded));
    assert(!decode_mtp_response(header.data(), header.size(), nullptr, 0,
                                7, 8, decoded));
    return 0;
}
