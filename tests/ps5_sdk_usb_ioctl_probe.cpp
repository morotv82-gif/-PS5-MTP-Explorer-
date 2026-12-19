#include <dev/usb/usb_ioctl.h>

#include <stddef.h>
#include <errno.h>
#include "ps5_usb_fs_bulk.h"
#include "ps5_usb_mtp_device.h"
#include "ps5_usb_mtp_connection.hpp"
#include "mtp_explorer/mtp_usb_descriptor_raw.h"
#include "mtp_explorer/mtp_wire_session.hpp"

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

using namespace mtp_explorer;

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
    if (ps5_usb_mtp_open_first(nullptr, 1, 1, 4096) != EINVAL) return -6;
    if (ps5_usb_mtp_bulk_read(nullptr, nullptr, 1, 100, nullptr) != ENODEV) return -7;
    ps5_usb_mtp_close(nullptr);
    if (ps5_usb_mtp_connection_open(nullptr, 1, 1, 4096, 1024) != EINVAL) return -13;
    if (ps5_usb_mtp_connection_close(nullptr) != EINVAL) return -14;
    Ps5UsbMtpConnection inactive{};
    if (ps5_usb_mtp_connection_close(&inactive) != 0) return -15;
    ps5_usb_mtp_connection_lost(nullptr);
    const uint8_t config[] = {
        9,2,32,0,1,1,0,0x80,50,
        9,4,2,0,2,6,1,1,0,
        7,5,0x81,2,64,0,0,
        7,5,0x02,2,64,0,0
    };
    MtpUsbInterfaceRaw parsed{};
    if (mtp_usb_find_interface_raw(config, sizeof(config), &parsed) != MTP_USB_DESCRIPTOR_OK) return -8;
    if (parsed.bulk_in_endpoint != 0x81 || parsed.bulk_out_endpoint != 0x02) return -9;
    if (parsed.interface_index != 0 || parsed.interface_number != 2) return -10;
    MtpWireSession wire{};
    mtp_wire_session_init(&wire, MtpWireTransport{});
    const MtpWireStatus unavailable = mtp_wire_session_open(&wire);
    if (unavailable.error != MtpWireError::NotConnected || !wire.poisoned) return -11;
    mtp_wire_session_transport_lost(&wire);
    if (wire.is_open || !wire.poisoned) return -12;
    return 0;
}
