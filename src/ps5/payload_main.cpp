#include <libusb20.h>

#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

namespace {

struct NotificationRequest {
    char useless1[45];
    char message[3075];
};

bool path_exists(const char* path, int& error_number) {
    struct stat info {};
    errno = 0;
    const bool exists = (::stat(path, &info) == 0);
    error_number = exists ? 0 : errno;
    return exists;
}

void collect_usb_diagnostics(
    bool& usb_control_present,
    int& usb_control_error,
    bool& usb_directory_present,
    int& usb_directory_error,
    int& device_count,
    int& host_mode_count,
    bool& backend_created) {

    usb_control_present = path_exists("/dev/usbctl", usb_control_error);
    usb_directory_present = path_exists("/dev/usb", usb_directory_error);
    device_count = 0;
    host_mode_count = 0;
    backend_created = false;

    // The FreeBSD UGEN backend performs device-descriptor and device-info
    // reads only during enumeration. It does not claim interfaces, change
    // configurations, reset devices, or submit endpoint transfers here.
    if (!usb_control_present || !usb_directory_present) {
        return;
    }

    libusb20_backend* backend = libusb20_be_alloc_ugen20();
    if (backend == nullptr) {
        return;
    }

    backend_created = true;
    libusb20_device* device = nullptr;
    while ((device = libusb20_be_device_foreach(backend, device)) != nullptr) {
        ++device_count;
        if (libusb20_dev_get_mode(device) == LIBUSB20_MODE_HOST) {
            ++host_mode_count;
        }
    }

    libusb20_be_free(backend);
}

constexpr char kStartupMessage[] =
    "PS5 MTP Explorer: read-only USB diagnostic loaded.";

}  // namespace

extern "C" int sceKernelSendNotificationRequest(
    int,
    NotificationRequest*,
    std::size_t,
    int);

int main() {
    bool usb_control_present = false;
    bool usb_directory_present = false;
    bool backend_created = false;
    int usb_control_error = 0;
    int usb_directory_error = 0;
    int device_count = 0;
    int host_mode_count = 0;

    collect_usb_diagnostics(
        usb_control_present,
        usb_control_error,
        usb_directory_present,
        usb_directory_error,
        device_count,
        host_mode_count,
        backend_created);

    NotificationRequest request{};
    std::snprintf(
        request.message,
        sizeof(request.message),
        "%s\n"
        "/dev/usbctl: %s (errno %d)\n"
        "/dev/usb: %s (errno %d)\n"
        "UGEN backend: %s\n"
        "Devices enumerated: %d\n"
        "Host-mode devices: %d\n"
        "No interface claim or USB data transfer was attempted.",
        kStartupMessage,
        usb_control_present ? "present" : "missing",
        usb_control_error,
        usb_directory_present ? "present" : "missing",
        usb_directory_error,
        backend_created ? "created" : "not created",
        device_count,
        host_mode_count);

    return sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}
