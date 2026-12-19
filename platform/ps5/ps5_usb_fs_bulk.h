#pragma once

#include <stdint.h>
#include <dev/usb/usb_ioctl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Low-level PS5/FreeBSD USB FS bulk pipe pair. The caller owns fd and must
// claim the MTP interface before init, then release it after destroy.
typedef struct Ps5UsbFsBulkDevice {
    int fd;
    struct usb_fs_endpoint endpoints[2];
    void* buffers[2];
    uint32_t lengths[2];
    uint32_t capacities[2];
    uint8_t endpoint_addresses[2];
    uint8_t opened[2];
    uint8_t initialized;
    uint8_t poisoned;
} Ps5UsbFsBulkDevice;

// Endpoint addresses must come from a validated MTP interface descriptor.
// The device owns no fd and never claims/releases the USB interface.
int ps5_usb_fs_bulk_init(Ps5UsbFsBulkDevice* device, int fd,
                         uint8_t bulk_in_address, uint8_t bulk_out_address,
                         uint32_t buffer_capacity);

// Returns 0 on success, otherwise an errno-style positive error code.
// On success, transferred reports actual bytes completed. A zero-byte
// completion is surfaced to the MTP exact-I/O layer, which rejects no progress.
int ps5_usb_fs_bulk_read(Ps5UsbFsBulkDevice* device, uint8_t* buffer,
                         uint32_t capacity, uint16_t timeout_ms,
                         uint32_t* transferred);
int ps5_usb_fs_bulk_write(Ps5UsbFsBulkDevice* device, const uint8_t* buffer,
                          uint32_t size, uint16_t timeout_ms,
                          uint32_t* transferred);

// Stops/closes initialized endpoint resources. Does not close fd or release
// the claimed interface. Safe to call repeatedly.
void ps5_usb_fs_bulk_destroy(Ps5UsbFsBulkDevice* device);

#ifdef __cplusplus
}
#endif
