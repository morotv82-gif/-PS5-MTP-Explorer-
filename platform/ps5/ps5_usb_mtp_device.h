#pragma once

#include "ps5_usb_fs_bulk.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Ps5UsbMtpDevice {
    int fd;
    int claimed;
    int interface_number;
    int interface_index;
    int configuration_index;
    uint16_t vendor_id;
    uint16_t product_id;
    uint8_t device_class;
    uint8_t device_subclass;
    uint8_t device_protocol;
    uint8_t bulk_in_endpoint;
    uint8_t bulk_out_endpoint;
    uint16_t bulk_in_max_packet_size;
    uint16_t bulk_out_max_packet_size;
    char device_path[64];
    Ps5UsbFsBulkDevice bulk;
} Ps5UsbMtpDevice;

// Scans /dev/ugen<bus>.<unit> nodes in the supplied bounded range. Only the
// currently active configuration is inspected; the function does not switch
// USB configurations or detach an existing interface driver.
// Returns 0 on success, otherwise a positive errno-style error code.
int ps5_usb_mtp_open_first(Ps5UsbMtpDevice* device,
                           uint8_t bus_count, uint8_t max_unit,
                           uint32_t bulk_buffer_capacity);

// Closes endpoint pipes, releases the claimed interface, and closes the fd.
void ps5_usb_mtp_close(Ps5UsbMtpDevice* device);

// Callback-compatible functions for MtpUsbFsBulkOps.
int ps5_usb_mtp_bulk_read(void* context, uint8_t* buffer, uint32_t capacity,
                          uint16_t timeout_ms, uint32_t* transferred);
int ps5_usb_mtp_bulk_write(void* context, const uint8_t* buffer, uint32_t size,
                           uint16_t timeout_ms, uint32_t* transferred);

#ifdef __cplusplus
}
#endif
