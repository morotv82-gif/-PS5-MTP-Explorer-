#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MtpUsbInterfaceRaw {
    uint8_t configuration_value;
    uint8_t interface_number;
    uint8_t interface_index;
    uint8_t alternate_setting;
    uint8_t bulk_in_endpoint;
    uint8_t bulk_out_endpoint;
    uint16_t bulk_in_max_packet_size;
    uint16_t bulk_out_max_packet_size;
} MtpUsbInterfaceRaw;

enum MtpUsbDescriptorResult {
    MTP_USB_DESCRIPTOR_OK = 0,
    MTP_USB_DESCRIPTOR_INVALID_ARGUMENT = 1,
    MTP_USB_DESCRIPTOR_MALFORMED = 2,
    MTP_USB_DESCRIPTOR_NOT_FOUND = 3
};

// Parses one complete raw USB configuration descriptor without STL or
// platform headers. Returns one of MtpUsbDescriptorResult.
int mtp_usb_find_interface_raw(const uint8_t* descriptors, size_t size,
                               MtpUsbInterfaceRaw* output);

#ifdef __cplusplus
}
#endif
