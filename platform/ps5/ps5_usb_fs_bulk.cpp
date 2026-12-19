#include "ps5_usb_fs_bulk.h"

#include <dev/usb/usb_ioctl.h>
#include <errno.h>
#ifndef ETIMEDOUT
#define ETIMEDOUT 60 /* FreeBSD errno value from the pinned PS5 SDK */
#endif
#include <poll.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <time.h>
#include <sys/ioctl.h>

#if defined(MTP_EXPLORER_USB_FS_TESTING)
extern "C" int mtp_usb_test_ioctl(int fd, unsigned long request, ...);
extern "C" int mtp_usb_test_poll(struct pollfd* descriptors, nfds_t count,
                                  int timeout_ms);
extern "C" int mtp_usb_test_clock_gettime(clockid_t clock_id,
                                          struct timespec* value);
#define ioctl mtp_usb_test_ioctl
#define poll mtp_usb_test_poll
#define clock_gettime mtp_usb_test_clock_gettime
#endif

#define PS5_USB_IN_INDEX 0
#define PS5_USB_OUT_INDEX 1

static int remaining_poll_timeout(const struct timespec* deadline,
                                  int* timeout_ms) {
    struct timespec now;
    int64_t seconds;
    int64_t nanoseconds;
    uint64_t remaining_ns;
    uint64_t rounded_ms;

    if (!deadline || !timeout_ms) return EINVAL;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
        return errno ? errno : EIO;

    seconds = (int64_t)deadline->tv_sec - (int64_t)now.tv_sec;
    nanoseconds = (int64_t)deadline->tv_nsec - (int64_t)now.tv_nsec;
    if (nanoseconds < 0) {
        --seconds;
        nanoseconds += 1000000000LL;
    }
    if (seconds < 0 || (seconds == 0 && nanoseconds <= 0)) {
        *timeout_ms = 0;
        return 0;
    }

    remaining_ns = (uint64_t)seconds * 1000000000ULL +
                   (uint64_t)nanoseconds;
    rounded_ms = (remaining_ns + 999999ULL) / 1000000ULL;
    *timeout_ms = rounded_ms > (uint64_t)INT_MAX
        ? INT_MAX : (int)rounded_ms;
    return 0;
}

static int transfer(Ps5UsbFsBulkDevice* device, int index, void* buffer,
                    uint32_t size, uint16_t timeout_ms, uint32_t* transferred) {
    struct usb_fs_start start;
    struct usb_fs_complete complete;
    struct pollfd descriptor;
    struct timespec deadline;
    int rc;
    int poll_timeout;
    int error;
    uint32_t actual;

    if (transferred) *transferred = 0;
    if (!device || !buffer || size == 0 || !transferred)
        return EINVAL;
    if (device->poisoned || !device->initialized || device->fd < 0 ||
        !device->opened[index])
        return ENODEV;
    if (size > device->capacities[index])
        return EINVAL;

    device->buffers[index] = buffer;
    device->lengths[index] = size;
    device->endpoints[index].aFrames = 0;
    device->endpoints[index].status = 0;
    device->endpoints[index].timeout = timeout_ms;
    device->endpoints[index].flags =
        index == PS5_USB_IN_INDEX ? USB_FS_FLAG_SINGLE_SHORT_OK : 0;

    start = {};
    start.ep_index = (uint8_t)index;
    if (ioctl(device->fd, USB_FS_START, &start) < 0) {
        device->poisoned = 1;
        return errno ? errno : EIO;
    }

    descriptor.fd = device->fd;
    descriptor.events = POLLIN;
    descriptor.revents = 0;
    if (clock_gettime(CLOCK_MONOTONIC, &deadline) < 0) {
        device->poisoned = 1;
        return errno ? errno : EIO;
    }
    deadline.tv_sec += timeout_ms / 1000;
    deadline.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        ++deadline.tv_sec;
        deadline.tv_nsec -= 1000000000L;
    }

    for (;;) {
        complete = {};
        rc = ioctl(device->fd, USB_FS_COMPLETE, &complete);
        if (rc == 0) break;
        if (errno != EBUSY && errno != EAGAIN && errno != EINTR) {
            device->poisoned = 1;
            return errno ? errno : EIO;
        }
        // EINTR does not mean the USB request completed. Wait for the
        // endpoint readiness under the original absolute deadline instead
        // of retrying USB_FS_COMPLETE in a signal-driven busy loop.
        descriptor.revents = 0;
        error = remaining_poll_timeout(&deadline, &poll_timeout);
        if (error != 0) {
            device->poisoned = 1;
            return error;
        }
        rc = poll(&descriptor, 1, poll_timeout);
        if (rc == 0) {
            struct usb_fs_stop stop;
            stop = {};
            stop.ep_index = (uint8_t)index;
            (void)ioctl(device->fd, USB_FS_STOP, &stop);
            device->poisoned = 1;
            return ETIMEDOUT;
        }
        if (rc < 0 && errno != EINTR) {
            device->poisoned = 1;
            return errno ? errno : EIO;
        }
        if (rc > 0 &&
            (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            // A disconnected or invalid descriptor must not spin through
            // USB_FS_COMPLETE/POLL on a permanently asserted HUP condition.
            // Poison the endpoint pair so reconnect creates fresh pipes.
            device->poisoned = 1;
            return ENODEV;
        }
        if (rc > 0 && !(descriptor.revents & POLLIN)) {
            device->poisoned = 1;
            return EIO;
        }
    }

    if (complete.ep_index != (uint8_t)index ||
        device->endpoints[index].aFrames != 1 ||
        device->endpoints[index].status != 0) {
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

    *device = {};
    device->fd = fd;
    device->endpoint_addresses[PS5_USB_IN_INDEX] = bulk_in_address;
    device->endpoint_addresses[PS5_USB_OUT_INDEX] = bulk_out_address;
    device->capacities[PS5_USB_IN_INDEX] = buffer_capacity;
    device->capacities[PS5_USB_OUT_INDEX] = buffer_capacity;

    device->endpoints[PS5_USB_IN_INDEX].ppBuffer = &device->buffers[PS5_USB_IN_INDEX];
    device->endpoints[PS5_USB_IN_INDEX].pLength = &device->lengths[PS5_USB_IN_INDEX];
    device->endpoints[PS5_USB_IN_INDEX].nFrames = 1;
    device->endpoints[PS5_USB_IN_INDEX].flags = USB_FS_FLAG_SINGLE_SHORT_OK;

    device->endpoints[PS5_USB_OUT_INDEX].ppBuffer = &device->buffers[PS5_USB_OUT_INDEX];
    device->endpoints[PS5_USB_OUT_INDEX].pLength = &device->lengths[PS5_USB_OUT_INDEX];
    device->endpoints[PS5_USB_OUT_INDEX].nFrames = 1;

    init = {};
    init.pEndpoints = device->endpoints;
    init.ep_index_max = 2;
    if (ioctl(fd, USB_FS_INIT, &init) < 0) {
        error = errno ? errno : EIO;
        device->fd = -1;
        return error;
    }
    device->initialized = 1;

    open_request = {};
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
    if (open_request.max_packet_length == 0 ||
        open_request.max_bufsize == 0 ||
        open_request.max_bufsize > buffer_capacity ||
        (open_request.max_bufsize % open_request.max_packet_length) != 0) {
        ps5_usb_fs_bulk_destroy(device);
        return EPROTO;
    }
    device->capacities[PS5_USB_IN_INDEX] = open_request.max_bufsize;

    open_request = {};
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
    if (open_request.max_packet_length == 0 ||
        open_request.max_bufsize == 0 ||
        open_request.max_bufsize > buffer_capacity ||
        (open_request.max_bufsize % open_request.max_packet_length) != 0) {
        ps5_usb_fs_bulk_destroy(device);
        return EPROTO;
    }
    device->capacities[PS5_USB_OUT_INDEX] = open_request.max_bufsize;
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
                close_request = {};
                close_request.ep_index = (uint8_t)index;
                (void)ioctl(device->fd, USB_FS_CLOSE, &close_request);
                device->opened[index] = 0;
            }
        }
        if (device->initialized) {
            struct usb_fs_uninit uninit;
            uninit = {};
            (void)ioctl(device->fd, USB_FS_UNINIT, &uninit);
        }
    }
    *device = {};
    device->fd = -1;
}
