#include "ps5_usb_fs_bulk.h"

#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <poll.h>
#include <time.h>

namespace {

struct usb_fs_endpoint* g_endpoints = nullptr;
int g_open_count = 0;
int g_close_count = 0;
int g_uninit_count = 0;
int g_stop_count = 0;
int g_complete_busy_count = 0;
uint8_t g_active_endpoint = 0;
int g_poll_timeout = 0;
int g_fail_second_open = 0;
uint32_t g_reported_max_bufsize = 65536;
uint16_t g_reported_packet_size = 512;
uint8_t g_last_out[32]{};
uint32_t g_last_out_size = 0;

void reset_fake() {
    g_endpoints = nullptr;
    g_open_count = 0;
    g_close_count = 0;
    g_uninit_count = 0;
    g_stop_count = 0;
    g_complete_busy_count = 0;
    g_active_endpoint = 0;
    g_poll_timeout = 0;
    g_fail_second_open = 0;
    g_reported_max_bufsize = 65536;
    g_reported_packet_size = 512;
    g_last_out_size = 0;
    std::memset(g_last_out, 0, sizeof(g_last_out));
}

int expect(bool condition, const char* message) {
    if (condition) return 0;
    std::fprintf(stderr, "FAIL: %s\n", message);
    return 1;
}

} // namespace

extern "C" int mtp_usb_test_ioctl(int fd, unsigned long request, ...) {
    (void)fd;
    va_list args;
    va_start(args, request);
    void* argument = va_arg(args, void*);
    va_end(args);

    if (request == USB_FS_INIT) {
        auto* init = static_cast<usb_fs_init*>(argument);
        if (!init || !init->pEndpoints || init->ep_index_max != 2) {
            errno = EINVAL;
            return -1;
        }
        g_endpoints = init->pEndpoints;
        return 0;
    }
    if (request == USB_FS_OPEN) {
        auto* open = static_cast<usb_fs_open*>(argument);
        if (!open) { errno = EINVAL; return -1; }
        ++g_open_count;
        if (g_fail_second_open && g_open_count == 2) {
            errno = EBUSY;
            return -1;
        }
        open->max_bufsize = g_reported_max_bufsize;
        open->max_packet_length = g_reported_packet_size;
        return 0;
    }
    if (request == USB_FS_START) {
        auto* start = static_cast<usb_fs_start*>(argument);
        if (!start || !g_endpoints || start->ep_index > 1) {
            errno = EINVAL;
            return -1;
        }
        g_active_endpoint = start->ep_index;
        auto& endpoint = g_endpoints[start->ep_index];
        if (!endpoint.ppBuffer || !endpoint.pLength) {
            errno = EFAULT;
            return -1;
        }
        if (start->ep_index == 0) {
            const char payload[] = "abc";
            std::memcpy(*endpoint.ppBuffer, payload, 3);
            *endpoint.pLength = 3;
        } else {
            g_last_out_size = *endpoint.pLength;
            if (g_last_out_size > sizeof(g_last_out)) {
                errno = EOVERFLOW;
                return -1;
            }
            std::memcpy(g_last_out, *endpoint.ppBuffer, g_last_out_size);
        }
        endpoint.aFrames = 1;
        endpoint.status = 0;
        return 0;
    }
    if (request == USB_FS_COMPLETE) {
        auto* complete = static_cast<usb_fs_complete*>(argument);
        if (!complete) { errno = EINVAL; return -1; }
        if (g_complete_busy_count > 0) {
            --g_complete_busy_count;
            errno = EBUSY;
            return -1;
        }
        complete->ep_index = g_active_endpoint;
        return 0;
    }
    if (request == USB_FS_STOP) {
        ++g_stop_count;
        return 0;
    }
    if (request == USB_FS_CLOSE) {
        ++g_close_count;
        return 0;
    }
    if (request == USB_FS_UNINIT) {
        ++g_uninit_count;
        return 0;
    }
    errno = ENOTTY;
    return -1;
}

extern "C" int mtp_usb_test_poll(struct pollfd* descriptors, nfds_t count,
                                  int timeout_ms) {
    (void)timeout_ms;
    if (g_poll_timeout) return 0;
    if (!descriptors || count != 1) { errno = EINVAL; return -1; }
    descriptors[0].revents = POLLIN;
    return 1;
}

extern "C" int mtp_usb_test_clock_gettime(clockid_t clock_id,
                                          struct timespec* value) {
    (void)clock_id;
    if (!value) { errno = EINVAL; return -1; }
    value->tv_sec = 100;
    value->tv_nsec = 0;
    return 0;
}

int main() {
    int failures = 0;
    Ps5UsbFsBulkDevice device{};
    uint8_t input[16]{};
    const uint8_t output[] = {'x', 'y', 'z'};
    uint32_t transferred = 0;

    reset_fake();
    failures += expect(ps5_usb_fs_bulk_init(&device, 7, 0x81, 0x02, 65536) == 0,
                       "valid endpoint pair should initialize");
    failures += expect(device.capacities[0] == 65536 &&
                       device.capacities[1] == 65536,
                       "capacity should reflect the USB_FS_OPEN result");
    failures += expect(ps5_usb_fs_bulk_read(&device, input, sizeof(input), 1000,
                                            &transferred) == 0,
                       "bulk IN should complete");
    failures += expect(transferred == 3 && std::memcmp(input, "abc", 3) == 0,
                       "bulk IN should expose actual bytes transferred");
    failures += expect(ps5_usb_fs_bulk_write(&device, output, sizeof(output), 1000,
                                             &transferred) == 0,
                       "bulk OUT should complete");
    failures += expect(transferred == sizeof(output) &&
                       g_last_out_size == sizeof(output) &&
                       std::memcmp(g_last_out, output, sizeof(output)) == 0,
                       "bulk OUT should submit the requested bytes");
    ps5_usb_fs_bulk_destroy(&device);
    failures += expect(g_close_count == 2 && g_uninit_count == 1,
                       "destroy should close both pipes and uninitialize once");

    reset_fake();
    g_reported_max_bufsize = 65535;
    failures += expect(ps5_usb_fs_bulk_init(&device, 7, 0x81, 0x02, 65536) == EPROTO,
                       "non-packet-aligned kernel buffer size must be rejected");
    failures += expect(g_close_count == 1 && g_uninit_count == 1,
                       "invalid first pipe must be cleaned up");

    reset_fake();
    g_reported_max_bufsize = 0;
    failures += expect(ps5_usb_fs_bulk_init(&device, 7, 0x81, 0x02, 65536) == EPROTO,
                       "zero negotiated buffer size must be rejected");
    failures += expect(g_close_count == 1 && g_uninit_count == 1,
                       "zero negotiated buffer size must clean up");

    reset_fake();
    g_reported_max_bufsize = 65537;
    failures += expect(ps5_usb_fs_bulk_init(&device, 7, 0x81, 0x02, 65536) == EPROTO,
                       "negotiated buffer larger than requested must be rejected");

    reset_fake();
    g_reported_packet_size = 0;
    failures += expect(ps5_usb_fs_bulk_init(&device, 7, 0x81, 0x02, 65536) == EPROTO,
                       "zero negotiated packet size must be rejected");

    reset_fake();
    g_fail_second_open = 1;
    failures += expect(ps5_usb_fs_bulk_init(&device, 7, 0x81, 0x02, 65536) == EBUSY,
                       "second endpoint open failure should propagate");
    failures += expect(g_close_count == 1 && g_uninit_count == 1,
                       "partial initialization must clean up the first pipe");

    reset_fake();
    failures += expect(ps5_usb_fs_bulk_init(&device, 7, 0x81, 0x02, 65536) == 0,
                       "timeout scenario setup should succeed");
    g_complete_busy_count = 1;
    g_poll_timeout = 1;
    failures += expect(ps5_usb_fs_bulk_read(&device, input, sizeof(input), 25,
                                            &transferred) == ETIMEDOUT,
                       "poll timeout should be reported");
    failures += expect(device.poisoned && g_stop_count == 1,
                       "timed out endpoint pair must be stopped and poisoned");
    ps5_usb_fs_bulk_destroy(&device);

    if (failures) return 1;
    std::puts("PS5 USB FS bulk mock tests passed");
    return 0;
}
