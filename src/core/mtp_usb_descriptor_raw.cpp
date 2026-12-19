#include "mtp_explorer/mtp_usb_descriptor_raw.h"

static uint16_t read_le16(const uint8_t* p) {
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

int mtp_usb_find_interface_raw(const uint8_t* data, size_t size,
                               MtpUsbInterfaceRaw* output) {
    int in_candidate = 0;
    MtpUsbInterfaceRaw candidate = {};
    uint8_t last_interface_number = 0;
    uint8_t next_interface_index = 0;
    uint8_t current_interface_index = 0;
    int have_interface = 0;
    size_t total;
    size_t offset = 0;

    if (output) *output = {};
    if (!data || !output || size < 9)
        return MTP_USB_DESCRIPTOR_INVALID_ARGUMENT;
    if (data[0] < 9 || data[1] != 0x02)
        return MTP_USB_DESCRIPTOR_MALFORMED;

    total = read_le16(data + 2);
    if (total < data[0] || total > size)
        return MTP_USB_DESCRIPTOR_MALFORMED;

    while (offset < total) {
        uint8_t length;
        uint8_t type;
        const uint8_t* d;

        if (total - offset < 2) return MTP_USB_DESCRIPTOR_MALFORMED;
        length = data[offset];
        type = data[offset + 1];
        if (length < 2 || length > total - offset)
            return MTP_USB_DESCRIPTOR_MALFORMED;
        d = data + offset;

        if (type == 0x04) {
            if (in_candidate && candidate.bulk_in_endpoint &&
                candidate.bulk_out_endpoint) {
                *output = candidate;
                return MTP_USB_DESCRIPTOR_OK;
            }
            in_candidate = 0;
            if (length < 9) return MTP_USB_DESCRIPTOR_MALFORMED;
            if (!have_interface || d[2] != last_interface_number) {
                if (have_interface) ++next_interface_index;
                last_interface_number = d[2];
                current_interface_index = next_interface_index;
                have_interface = 1;
            }
            in_candidate = d[5] == 0x06 && d[6] == 0x01 && d[7] == 0x01;
            if (in_candidate) {
                candidate = {};
                candidate.configuration_value = data[5];
                candidate.interface_number = d[2];
                candidate.interface_index = current_interface_index;
                candidate.alternate_setting = d[3];
            }
        } else if (type == 0x05 && in_candidate) {
            uint8_t address;
            uint16_t packet;
            if (length < 7) return MTP_USB_DESCRIPTOR_MALFORMED;
            // MTP devices may expose an optional interrupt-IN event
            // endpoint alongside the two bulk endpoints. It is not part
            // of the bulk data pipe pair and must be ignored here.
            if ((d[3] & 0x03) != 0x02) {
                offset += length;
                continue;
            }
            address = d[2];
            // Bulk endpoint addresses reserve bits 6:4 and must use a
            // non-zero endpoint number. Bulk bmAttributes is exactly 0x02;
            // high-bandwidth transaction bits in wMaxPacketSize are not
            // defined for bulk endpoints.
            if ((address & 0x70) != 0 || (address & 0x0f) == 0 ||
                d[3] != 0x02)
                return MTP_USB_DESCRIPTOR_MALFORMED;
            packet = read_le16(d + 4);
            if ((packet & 0xf800) != 0 || (packet & 0x07ff) == 0)
                return MTP_USB_DESCRIPTOR_MALFORMED;
            if ((address & 0x80) != 0) {
                if (candidate.bulk_in_endpoint)
                    return MTP_USB_DESCRIPTOR_MALFORMED;
                candidate.bulk_in_endpoint = address;
                candidate.bulk_in_max_packet_size = packet;
            } else {
                if (candidate.bulk_out_endpoint)
                    return MTP_USB_DESCRIPTOR_MALFORMED;
                candidate.bulk_out_endpoint = address;
                candidate.bulk_out_max_packet_size = packet;
            }
            // Endpoint fields have been validated and recorded.
        }
        offset += length;
    }

    if (in_candidate && candidate.bulk_in_endpoint &&
        candidate.bulk_out_endpoint) {
        *output = candidate;
        return MTP_USB_DESCRIPTOR_OK;
    }
    return MTP_USB_DESCRIPTOR_NOT_FOUND;
}
