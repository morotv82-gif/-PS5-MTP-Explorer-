#include <cstddef>
#include <dev/usb/usb_ioctl.h>

static_assert(sizeof(usb_device_info) > 0, "USB device-info ABI must be declared");
static_assert(sizeof(usb_fs_endpoint) > 0, "USB endpoint transfer ABI must be declared");
static_assert(sizeof(usb_fs_init) > 0, "USB filesystem initialization ABI must be declared");

constexpr unsigned long kRequiredUsbIoctls[] = {
    USB_DEVICEINFO,
    USB_GET_DEVICE_DESC,
    USB_GET_CONFIG_DESC,
    USB_GET_FULL_DESC,
    USB_CLAIM_INTERFACE,
    USB_RELEASE_INTERFACE,
    USB_FS_INIT,
    USB_FS_OPEN,
    USB_FS_START,
    USB_FS_COMPLETE,
    USB_FS_STOP,
    USB_FS_CLOSE,
    USB_FS_UNINIT,
};

int main() {
    return (sizeof(kRequiredUsbIoctls) / sizeof(kRequiredUsbIoctls[0]) == 13)
        ? 0
        : 1;
}
