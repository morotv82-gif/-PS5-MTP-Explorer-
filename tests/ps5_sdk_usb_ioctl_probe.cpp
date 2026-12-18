#include <dev/usb/usb_ioctl.h>

#include <stddef.h>
#include <errno.h>
#include "ps5_usb_fs_bulk.h"

extern "C" {
#include <ps5/payload_main.h>
}

static_assert(USB_TEMP_MTP == 2, "Expected MTP USB template constant");
static_assert(USB_FS_MAX_BUFSIZE == (1U << 18), "Unexpected USB FS buffer limit");
static_assert(sizeof(usb_device_info) > 0, "USB device info ABI is missing");
static_assert(sizeof(usb_fs_endpoint) > 0, "USB endpoint ABI is missing");
static_assert(sizeof(usb_fs_init) > 0, "USB FS init ABI is missing");
static_assert(sizeof(usb_fs_open) > 0, "USB FS open ABI is missing");

static volatile unsigned long usb_ioctl_requests[] = {
    USB_DISCOVER,
    USB_DEVICEINFO,
    USB_GET_DEVICE_DESC,
    USB_GET_CONFIG_DESC,
    USB_CLAIM_INTERFACE,
    USB_RELEASE_INTERFACE,
    USB_FS_INIT,
    USB_FS_UNINIT,
    USB_FS_OPEN,
    USB_FS_CLOSE,
    USB_FS_START,
    USB_FS_STOP,
    USB_FS_COMPLETE
};

extern "C" int payload_main(struct payload_args*) {
    usb_device_info device_info{};
    usb_fs_endpoint endpoint{};
    usb_fs_init init{};
    usb_fs_open open{};
    usb_fs_start start{};
    usb_fs_complete complete{};

    const size_t abi_size = sizeof(device_info) + sizeof(endpoint) +
        sizeof(init) + sizeof(open) + sizeof(start) + sizeof(complete);
    if (abi_size == 0 || usb_ioctl_requests[0] == 0) return -3;
    if (ps5_usb_fs_bulk_init(nullptr, -1, 0x81, 0x02, 4096) != EINVAL) return -4;
    if (ps5_usb_fs_bulk_read(nullptr, nullptr, 1, 100, nullptr) != EINVAL) return -5;
    return 0;
}
