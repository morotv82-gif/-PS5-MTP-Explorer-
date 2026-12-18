#include "mtp_explorer/mtp_device_info.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace mtp_explorer;

static void u16(std::vector<std::uint8_t>& b, std::uint16_t v) {
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}
static void u32(std::vector<std::uint8_t>& b, std::uint32_t v) {
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
    b.push_back(static_cast<std::uint8_t>(v >> 16));
    b.push_back(static_cast<std::uint8_t>(v >> 24));
}
static void mtp_string(std::vector<std::uint8_t>& b, const char* ascii) {
    std::size_t n = 0;
    while (ascii[n] != '\0') ++n;
    b.push_back(static_cast<std::uint8_t>(n + 1));
    for (std::size_t i = 0; i < n; ++i) u16(b, static_cast<std::uint8_t>(ascii[i]));
    u16(b, 0);
}
static void mtp_string_units(std::vector<std::uint8_t>& b,
                              const std::uint16_t* units, std::size_t count) {
    b.push_back(static_cast<std::uint8_t>(count + 1));
    for (std::size_t i = 0; i < count; ++i) u16(b, units[i]);
    u16(b, 0);
}
static void empty_array(std::vector<std::uint8_t>& b) { u32(b, 0); }

int main() {
    std::vector<std::uint8_t> bytes;
    u16(bytes, 100); u32(bytes, 6); u16(bytes, 100);
    mtp_string(bytes, "Android"); u16(bytes, 0);
    u32(bytes, 2); u16(bytes, 0x1001); u16(bytes, 0x1002);
    empty_array(bytes); empty_array(bytes); empty_array(bytes); empty_array(bytes);
    const std::uint16_t manufacturer_units[] = {'G', 0x00e9};
    mtp_string_units(bytes, manufacturer_units, 2);
    mtp_string(bytes, "Test Phone");
    mtp_string(bytes, "1.0"); mtp_string(bytes, "ABC123");

    MtpDeviceInfo info;
    assert(parse_mtp_device_info(bytes.data(), bytes.size(), info).ok());
    assert(info.manufacturer == "G\\xc3\\xa9");
    assert(info.model == "Test Phone");
    assert(info.operations_supported.size() == 2);
    assert(info.operations_supported[0] == 0x1001);

    bytes.push_back(0); // trailing bytes are rejected
    assert(!parse_mtp_device_info(bytes.data(), bytes.size(), info).ok());

    const std::uint8_t truncated[] = {100, 0};
    assert(!parse_mtp_device_info(truncated, sizeof(truncated), info).ok());
    return 0;
}
