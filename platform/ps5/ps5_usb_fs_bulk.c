#include "ps5_usb_fs_bulk.h"

#include <dev/usb/usb_ioctl.h>
#include <errno.h>
#include <poll.h>
#include <stddef.h>
#include <string.h>
#include <sys/ioctl.h>

#define PS5_USB_IN_INDEX 0
#define PS5_USB_OUT_INDEX 1

static struct usb_fs_endpoint g_endpoints[2];

static int valid_device(const Ps5UsbFsBulkDevice* device) {
    return device && device->initialized && !device->poisoned && device->fd >= 0;
}

static int transfer(Ps5UsbFsBulkDevice* device, int index, void* buffer,
                    uint32_t size, uint16_t timeout_ms, uint32_t* transferred) {
    struct usb_fs_start start;
    struct usb_fs_complete complete;
    struct pollfd descriptor;
    int rc;
    uint32_t actual;

    if (transferred) *transferred = 0;
    if (!valid_device(device) || !buffer || size == 0 || !transferred ||
        !device->opened[index] || size > device->capacities[index])
        return EINVAL;

    device->buffers[index] = buffer;
    device->lengths[index] = size;
    device->endpoint_storage[index].aFrames = 0;
    device->endpoint_storage[index].status = 0;
    device->endpoint_storage[index].timeout = timeout_ms;
    device->endpoint_storage[index].flags =
        index == PS5_USB_IN_INDEX ? USB_FS_FLAG_SINGLE_SHORT_OK : 0;

    memset(&start, 0, sizeof(start));
    start.ep_index = (uint8_t)index;
    if (ioctl(device->fd, USB_FS_START, &start) < 0) {
        device->poisoned = 1;
        return errno ? errno : EIO;
    }

    descriptor.fd = device->fd;
    descriptor.events = POLLIN;
    descriptor.revents = 0;

    for (;;) {
        memset(&complete, 0, sizeof(complete));
        rc = ioctl(device->fd, USB_FS_COMPLETE, &complete);
        if (rc == 0) break;
        if (errno != EBUSY && errno != EAGAIN && errno != EINTR) {
            device->poisoned = 1;
            return errno ? errno : EIO;
        }
        if (errno == EINTR) continue;

        descriptor.revents = 0;
        rc = poll(&descriptor, 1, timeout_ms);
        if (rc == 0) {
            struct usb_fs_stop stop;
            memset(&stop, 0, sizeof(stop));
            stop.ep_index = (uint8_t)index;
            (void)ioctl(device->fd, USB_FS_STOP, &stop);
            device->poisoned = 1;
            return ETIMEDOUT;
        }
        if (rc < 0 && errno != EINTR) {
            device->poisoned = 1;
            return errno ? errno : EIO;
        }
    }

    if (complete.ep_index != (uint8_t)index ||
        device->endpoint_storage[index].aFrames != 1 ||
        device->endpoint_storage[index].status != 0) {
        device->poisoned = 1;
        return EIO;
    }

    actual = device->lengths[index];
    if (actual > size) {
        device->poisoned = 1;
        return EIO;
    }
    *transferred = actual;
    return 0;
}

int ps5_usb_fs_bulk_init(Ps5UsbFsBulkDevice* device, int fd,
                         uint8_t bulk_in_address, uint8_t bulk_out_address,
                         uint32_t buffer_capacity) {
    struct usb_fs_init init;
    struct usb_fs_open open_request;
    int error;

    if (!device || fd < 0 || buffer_capacity == 0 ||
        buffer_capacity > USB_FS_MAX_BUFSIZE ||
        !(bulk_in_address & 0x80) || (bulk_out_address & 0x80) ||
        (bulk_in_address & 0x0f) == 0 || (bulk_out_address & 0x0f) == 0)
        return EINVAL;

    memset(device, 0, sizeof(*device));
    memset(g_endpoints, 0, sizeof(g_endpoints));
    device->fd = fd;
    device->endpoint_storage = g_endpoints;
    device->endpoint_addresses[PS5_USB_IN_INDEX] = bulk_in_address;
    device->endpoint_addresses[PS5_USB_OUT_INDEX] = bulk_out_address;
    device->capacities[PS5_USB_IN_INDEX] = buffer_capacity;
    device->capacities[PS5_USB_OUT_INDEX] = buffer_capacity;

    g_endpoints[PS5_USB_IN_INDEX].ppBuffer = &device->buffers[PS5_USB_IN_INDEX];
    g_endpoints[PS5_USB_IN_INDEX].pLength = &device->lengths[PS5_USB_IN_INDEX];
    g_endpoints[PS5_USB_IN_INDEX].nFrames = 1;
    g_endpoints[PS5_USB_IN_INDEX].flags = USB_FS_FLAG_SINGLE_SHORT_OK;

    g_endpoints[PS5_USB_OUT_INDEX].ppBuffer = &device->buffers[PS5_USB_OUT_INDEX];
    g_endpoints[PS5_USB_OUT_INDEX].pLength = &device->lengths[PS5_USB_OUT_INDEX];
    g_endpoints[PS5_USB_OUT_INDEX].nFrames = 1;

    memset(&init, 0, sizeof(init));
    init.pEndpoints = g_endpoints;
    init.ep_index_max = 2;
    if (ioctl(fd, USB_FS_INIT, &init) < 0) {
        error = errno ? errno : EIO;
        device->fd = -1;
        device->endpoint_storage = NULL;
        return error;
    }
    device->initialized = 1;

    memset(&open_request, 0, sizeof(open_request));
    open_request.ep_index = PS5_USB_IN_INDEX;
    open_request.ep_no = bulk_in_address;
    open_request.max_bufsize = buffer_capacity;
    open_request.max_frames = 1;
    if (ioctl(fd, USB_FS_OPEN, &open_request) < 0) {
        error = errno ? errno : EIO;
        ps5_usb_fs_bulk_destroy(device);
        return error;
    }
    device->opened[PS5_USB_IN_INDEX] = 1;

    memset(&open_request, 0, sizeof(open_request));
    open_request.ep_index = PS5_USB_OUT_INDEX;
    open_request.ep_no = bulk_out_address;
    open_request.max_bufsize = buffer_capacity;
    open_request.max_frames = 1;
    if (ioctl(fd, USB_FS_OPEN, &open_request) < 0) {
        error = errno ? errno : EIO;
        ps5_usb_fs_bulk_destroy(device);
        return error;
    }
    device->opened[PS5_USB_OUT_INDEX] = 1;
    return 0;
}

int ps5_usb_fs_bulk_read(Ps5UsbFsBulkDevice* device, uint8_t* buffer,
                         uint32_t capacity, uint16_t timeout_ms,
                         uint32_t* transferred) {
    return transfer(device, PS5_USB_IN_INDEX, buffer, capacity,
                    timeout_ms, transferred);
}

int ps5_usb_fs_bulk_write(Ps5UsbFsBulkDevice* device, const uint8_t* buffer,
                          uint32_t size, uint16_t timeout_ms,
                          uint32_t* transferred) {
    return transfer(device, PS5_USB_OUT_INDEX, (void*)buffer, size,
                    timeout_ms, transferred);
}

void ps5_usb_fs_bulk_destroy(Ps5UsbFsBulkDevice* device) {
    int index;
    if (!device) return;
    if (device->fd >= 0) {
        for (index = 0; index < 2; ++index) {
            if (device->opened[index]) {
                struct usb_fs_close close_request;
                memset(&close_request, 0, sizeof(close_request));
                close_request.ep_index = (uint8_t)index;
                (void)ioctl(device->fd, USB_FS_CLOSE, &close_request);
                device->opened[index] = 0;
            }
        }
        if (device->initialized) {
            struct usb_fs_uninit uninit;
            memset(&uninit, 0, sizeof(uninit));
            (void)ioctl(device->fd, USB_FS_UNINIT, &uninit);
        }
    }
    memset(device, 0, sizeof(*device));
    device->fd = -1;
}
