#include "mtp_explorer/mtp_usb_descriptor.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace mtp_explorer;

static void u16(std::vector<std::uint8_t>& b, std::uint16_t v) {
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}

static void interface(std::vector<std::uint8_t>& b,
                      std::uint8_t number,
                      std::uint8_t alternate,
                      std::uint8_t cls,
                      std::uint8_t sub,
                      std::uint8_t proto,
                      std::uint8_t endpoint_count = 2) {
    b.insert(b.end(), {9, 4, number, alternate, endpoint_count, cls, sub, proto, 0});
}

static void endpoint(std::vector<std::uint8_t>& b,
                     std::uint8_t address,
                     std::uint8_t attributes,
                     std::uint16_t packet) {
    b.insert(b.end(), {7, 5, address, attributes});
    u16(b, packet);
    b.push_back(0);
}

static std::vector<std::uint8_t> configuration() {
    std::vector<std::uint8_t> b{9, 2, 0, 0, 1, 1, 0, 0x80, 50};
    interface(b, 0, 0, 0xff, 0, 0, 1); // unrelated vendor interface
    endpoint(b, 0x81, 2, 512);
    interface(b, 1, 0, 0x06, 0x01, 0x01, 3); // MTP/PTP
    endpoint(b, 0x02, 2, 512); // bulk OUT
    endpoint(b, 0x83, 3, 16);  // optional interrupt IN
    endpoint(b, 0x84, 2, 512); // bulk IN
    const auto total = static_cast<std::uint16_t>(b.size());
    b[2] = static_cast<std::uint8_t>(total);
    b[3] = static_cast<std::uint8_t>(total >> 8);
    return b;
}

int main() {
    MtpUsbInterface found;
    auto bytes = configuration();
    assert(find_mtp_usb_interface(bytes.data(), bytes.size(), found).ok());
    assert(found.interface_number == 1);
    assert(found.alternate_setting == 0);
    assert(found.bulk_in_endpoint == 0x84);
    assert(found.bulk_out_endpoint == 0x02);
    assert(found.interrupt_in_endpoint == 0x83);
    assert(found.bulk_in_max_packet_size == 512);
    assert(found.bulk_out_max_packet_size == 512);

    // Alternate setting zero without bulk endpoints must not hide a usable
    // alternate setting one for the same MTP interface.
    std::vector<std::uint8_t> alternate{9, 2, 0, 0, 1, 1, 0, 0x80, 50};
    interface(alternate, 2, 0, 0x06, 0x01, 0x01, 0);
    interface(alternate, 2, 1, 0x06, 0x01, 0x01, 2);
    endpoint(alternate, 0x05, 2, 64);
    endpoint(alternate, 0x86, 2, 64);
    const auto alternate_size = static_cast<std::uint16_t>(alternate.size());
    alternate[2] = static_cast<std::uint8_t>(alternate_size);
    alternate[3] = static_cast<std::uint8_t>(alternate_size >> 8);
    assert(find_mtp_usb_interface(alternate.data(), alternate.size(), found).ok());
    assert(found.interface_number == 2);
    assert(found.alternate_setting == 1);

    auto no_bulk = std::vector<std::uint8_t>{9, 2, 0, 0, 1, 1, 0, 0x80, 50};
    interface(no_bulk, 3, 0, 0x06, 0x01, 0x01, 0);
    const auto no_bulk_size = static_cast<std::uint16_t>(no_bulk.size());
    no_bulk[2] = static_cast<std::uint8_t>(no_bulk_size);
    no_bulk[3] = static_cast<std::uint8_t>(no_bulk_size >> 8);
    assert(find_mtp_usb_interface(no_bulk.data(), no_bulk.size(), found).code ==
           ErrorCode::NotFound);

    auto wrong_endpoint_count = configuration();
    wrong_endpoint_count[13] = 2; // vendor interface claims two endpoints, only one follows
    assert(find_mtp_usb_interface(wrong_endpoint_count.data(),
                                  wrong_endpoint_count.size(),
                                  found).code == ErrorCode::ProtocolError);

    auto endpoint_without_interface = std::vector<std::uint8_t>{
        9, 2, 16, 0, 0, 1, 0, 0x80, 50, 7, 5, 0x81, 2, 64, 0, 0
    };
    assert(find_mtp_usb_interface(endpoint_without_interface.data(),
                                 endpoint_without_interface.size(),
                                 found).code == ErrorCode::ProtocolError);

    auto truncated = bytes;
    truncated[2] = 0xff;
    truncated[3] = 0x7f;
    assert(!find_mtp_usb_interface(truncated.data(), truncated.size(), found).ok());

    const std::uint8_t empty[] = {9, 2, 9, 0, 0, 0, 0, 0x80, 0};
    assert(!find_mtp_usb_interface(empty, sizeof(empty), found).ok());
    assert(!find_mtp_usb_interface(nullptr, 0, found).ok());
    assert(found.bulk_in_endpoint == 0);
    assert(found.bulk_out_endpoint == 0);

    auto malformed = configuration();
    malformed[9] = 1; // zero-length first descriptor after configuration
    assert(!find_mtp_usb_interface(malformed.data(), malformed.size(), found).ok());
    return 0;
}
