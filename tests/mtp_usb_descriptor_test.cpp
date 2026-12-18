#include "mtp_explorer/mtp_usb_descriptor.hpp"

#include <array>
#include <cassert>
#include <cstdint>

using namespace mtp_explorer;

static const std::array<std::uint8_t, 32> valid = {
    9, 2, 32, 0, 1, 1, 0, 0x80, 50,
    9, 4, 2, 0, 2, 6, 1, 1, 0,
    7, 5, 0x81, 2, 64, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0
};

int main() {
    MtpUsbInterface info{};
    assert(find_mtp_usb_interface(valid.data(), valid.size(), info).ok());
    assert(info.configuration_value == 1);
    assert(info.interface_number == 2);
    assert(info.interface_index == 0);
    assert(info.alternate_setting == 0);
    assert(info.bulk_in_endpoint == 0x81);
    assert(info.bulk_out_endpoint == 0x02);
    assert(info.bulk_in_max_packet_size == 64);
    assert(info.bulk_out_max_packet_size == 64);

    const std::array<std::uint8_t, 41> second_interface = {
        9, 2, 41, 0, 2, 1, 0, 0x80, 50,
        9, 4, 0, 0, 0, 3, 1, 1, 0,
        9, 4, 4, 0, 2, 6, 1, 1, 0,
        7, 5, 0x84, 2, 64, 0, 0,
        7, 5, 0x04, 2, 64, 0, 0
    };
    assert(find_mtp_usb_interface(second_interface.data(),
                                  second_interface.size(), info).ok());
    assert(info.interface_number == 4);
    assert(info.interface_index == 1);
    assert(info.bulk_in_endpoint == 0x84);
    assert(info.bulk_out_endpoint == 0x04);

    assert(!find_mtp_usb_interface(nullptr, 0, info).ok());
    assert(!find_mtp_usb_interface(valid.data(), 8, info).ok());

    auto bad_total = valid;
    bad_total[2] = 0xff;
    bad_total[3] = 0x7f;
    assert(!find_mtp_usb_interface(bad_total.data(), bad_total.size(), info).ok());

    auto no_in = valid;
    no_in[20] = 0x02;
    assert(!find_mtp_usb_interface(no_in.data(), no_in.size(), info).ok());

    auto no_mtp = valid;
    no_mtp[14] = 0xff;
    assert(!find_mtp_usb_interface(no_mtp.data(), no_mtp.size(), info).ok());

    auto bad_endpoint = valid;
    bad_endpoint[18] = 6;
    assert(!find_mtp_usb_interface(bad_endpoint.data(), bad_endpoint.size(), info).ok());

    auto zero_packet = valid;
    zero_packet[22] = 0;
    zero_packet[23] = 0;
    assert(!find_mtp_usb_interface(zero_packet.data(), zero_packet.size(), info).ok());

    auto zero_endpoint = valid;
    zero_endpoint[20] = 0x80;
    assert(!find_mtp_usb_interface(zero_endpoint.data(), zero_endpoint.size(), info).ok());

    auto reserved_endpoint_address = valid;
    reserved_endpoint_address[20] = 0x91;
    assert(!find_mtp_usb_interface(reserved_endpoint_address.data(),
                                   reserved_endpoint_address.size(), info).ok());

    auto reserved_bulk_attributes = valid;
    reserved_bulk_attributes[21] = 0x42;
    assert(!find_mtp_usb_interface(reserved_bulk_attributes.data(),
                                   reserved_bulk_attributes.size(), info).ok());

    auto reserved_packet_bits = valid;
    reserved_packet_bits[23] = 0x08;
    assert(!find_mtp_usb_interface(reserved_packet_bits.data(),
                                   reserved_packet_bits.size(), info).ok());

    const std::array<std::uint8_t, 39> with_interrupt_event_endpoint = {
        9, 2, 39, 0, 1, 1, 0, 0x80, 50,
        9, 4, 2, 0, 3, 6, 1, 1, 0,
        7, 5, 0x81, 2, 64, 0, 0,
        7, 5, 0x83, 3, 16, 0, 4,
        7, 5, 0x02, 2, 64, 0, 0
    };
    assert(find_mtp_usb_interface(with_interrupt_event_endpoint.data(),
                                  with_interrupt_event_endpoint.size(), info).ok());
    assert(info.bulk_in_endpoint == 0x81);
    assert(info.bulk_out_endpoint == 0x02);
    return 0;
}
