#pragma once

#include <stdint.h>
#include <sys/ioctl.h>

/* Minimal ABI-compatible subset of the pinned PS5Dev SDK FreeBSD USB FS ABI. */
#define USB_FS_MAX_BUFSIZE (1U << 18)
#define USB_FS_FLAG_SINGLE_SHORT_OK 0x0001

struct usb_fs_start { uint8_t ep_index; };
struct usb_fs_stop { uint8_t ep_index; };
struct usb_fs_complete { uint8_t ep_index; };

struct usb_fs_endpoint {
    void** ppBuffer;
    uint32_t* pLength;
    uint32_t nFrames;
    uint32_t aFrames;
    uint16_t flags;
    uint16_t timeout;
    uint16_t isoc_time_complete;
    int status;
};

struct usb_fs_init {
    struct usb_fs_endpoint* pEndpoints;
    uint8_t ep_index_max;
};
struct usb_fs_uninit { uint8_t dummy; };
struct usb_fs_open {
    uint32_t max_bufsize;
    uint32_t max_frames;
    uint16_t max_packet_length;
    uint8_t dev_index;
    uint8_t ep_index;
    uint8_t ep_no;
};
struct usb_fs_close { uint8_t ep_index; };

#define USB_FS_START _IOW('U', 192, struct usb_fs_start)
#define USB_FS_STOP _IOW('U', 193, struct usb_fs_stop)
#define USB_FS_COMPLETE _IOR('U', 194, struct usb_fs_complete)
#define USB_FS_INIT _IOW('U', 195, struct usb_fs_init)
#define USB_FS_UNINIT _IOW('U', 196, struct usb_fs_uninit)
#define USB_FS_OPEN _IOWR('U', 197, struct usb_fs_open)
#define USB_FS_CLOSE _IOW('U', 198, struct usb_fs_close)
