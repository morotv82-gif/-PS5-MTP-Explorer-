#include "mtp_explorer/ps5_ugen_mtp_transport.hpp"
#include "mtp_explorer/mtp_session.hpp"
#include "mtp_explorer/mtp_storage_info.hpp"
#include "mtp_explorer/posix_filesystem_provider.hpp"

#include <libusb20.h>
#include <libusb20_desc.h>

#include <sys/stat.h>
#include <sys/mount.h>
#include <unistd.h>

#include <fcntl.h>
#include <cstddef>
#include <cerrno>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

struct NotificationRequest {
    char useless1[45];
    char message[3075];
};

bool has_mtp_bulk_altsetting(const libusb20_interface& iface) {
    const auto& desc = iface.desc;
    if (desc.bInterfaceClass != 0x06 ||
        desc.bInterfaceSubClass != 0x01 ||
        desc.bInterfaceProtocol != 0x01 ||
        desc.bNumEndpoints != iface.num_endpoints ||
        (iface.num_endpoints != 0 && iface.endpoints == nullptr)) {
        return false;
    }

    bool bulk_in = false;
    bool bulk_out = false;
    for (std::uint8_t i = 0; i < iface.num_endpoints; ++i) {
        const auto& endpoint = iface.endpoints[i].desc;
        if ((endpoint.bmAttributes & 0x03) != 0x02 ||
            endpoint.wMaxPacketSize == 0 ||
            (endpoint.bEndpointAddress & 0x0f) == 0 ||
            (endpoint.bEndpointAddress & 0x70) != 0) {
            continue;
        }
        if ((endpoint.bEndpointAddress & 0x80) != 0) {
            bulk_in = true;
        } else {
            bulk_out = true;
        }
    }
    return bulk_in && bulk_out;
}

bool has_mtp_bulk_interface(const libusb20_config& config) {
    if (config.num_interface != 0 && config.interface == nullptr) {
        return false;
    }
    for (std::uint8_t i = 0; i < config.num_interface; ++i) {
        const auto& first = config.interface[i];
        if (has_mtp_bulk_altsetting(first)) {
            return true;
        }
        for (std::uint8_t alt = 0;
             first.altsetting != nullptr && alt < first.num_altsetting;
             ++alt) {
            if (has_mtp_bulk_altsetting(first.altsetting[alt])) {
                return true;
            }
        }
    }
    return false;
}

bool is_usb_mass_storage_source(const char* source) {
    if (source == nullptr || std::strncmp(source, "/dev/da", 7) != 0) return false;
    return source[7] >= '0' && source[7] <= '9';
}

std::string save_report_to_usb(const char* report) {
    if (report == nullptr) return {};
    struct statfs* mounts = nullptr;
    const int count = ::getmntinfo(&mounts, MNT_NOWAIT);
    if (count <= 0 || mounts == nullptr) return {};
    for (int i = 0; i < count; ++i) {
        const auto& mount = mounts[i];
        if ((mount.f_flags & MNT_RDONLY) != 0 ||
            !is_usb_mass_storage_source(mount.f_mntfromname) ||
            mount.f_mntonname[0] != '/' || std::strcmp(mount.f_mntonname, "/") == 0) continue;
        const int dirfd = ::open(mount.f_mntonname, O_RDONLY | O_DIRECTORY);
        if (dirfd < 0) continue;
        int fd = -1;
        char filename[48]{};
        for (unsigned int n = 0; n < 10; ++n) {
            if (n == 0) std::snprintf(filename, sizeof(filename), "mtp_diagnostic.log");
            else std::snprintf(filename, sizeof(filename), "mtp_diagnostic_%u.log", n);
            fd = ::openat(dirfd, filename, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
            if (fd >= 0 || errno != EEXIST) break;
        }
        bool saved = false;
        if (fd >= 0) {
            const std::size_t length = std::strlen(report);
            std::size_t offset = 0;
            bool ok = true;
            while (offset < length) {
                const ssize_t n = ::write(fd, report + offset, length - offset);
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) { ok = false; break; }
                offset += static_cast<std::size_t>(n);
            }
            if (ok && ::fsync(fd) == 0) saved = true;
            ::close(fd);
            if (!saved) (void)::unlinkat(dirfd, filename, 0);
        }
        ::close(dirfd);
        if (saved) return std::string(mount.f_mntonname) + "/" + filename;
    }
    return {};
}
bool path_exists(const char* path, bool* is_directory = nullptr) {
    struct stat info {};
    if (stat(path, &info) != 0) {
        if (is_directory) {
            *is_directory = false;
        }
        return false;
    }
    if (is_directory) {
        *is_directory = S_ISDIR(info.st_mode);
    }
    return true;
}

}  // namespace

extern "C" int sceKernelSendNotificationRequest(
    int,
    NotificationRequest*,
    std::size_t,
    int);

int main() {
    // Link-check the rooted PS5 filesystem provider without guessing or
    // registering any internal/external storage path.
    mtp_explorer::PosixFileSystemProvider filesystem_provider;
    std::vector<mtp_explorer::StorageRoot> configured_roots;
    (void)filesystem_provider.enumerate_roots(configured_roots);

    bool usb_dir_is_directory = false;
    const bool usbctl_exists = path_exists("/dev/usbctl");
    const bool usb_dir_exists = path_exists("/dev/usb", &usb_dir_is_directory);
    const bool usbctl_readable = access("/dev/usbctl", R_OK) == 0;
    const bool usb_dir_readable = access("/dev/usb", R_OK | X_OK) == 0;

    std::size_t device_count = 0;
    std::size_t host_device_count = 0;
    std::size_t config_readable_count = 0;
    std::size_t mtp_candidate_count = 0;

    struct statfs* mounted_filesystems = nullptr;
    const int mount_count = ::getmntinfo(&mounted_filesystems, MNT_NOWAIT);
    char mount_summary[1400]{};
    std::size_t mount_summary_size = 0;
    if (mount_count < 0) {
        std::snprintf(mount_summary, sizeof(mount_summary),
                      "Mount table unavailable (getmntinfo failed).");
    } else {
        const int shown_mounts = mount_count < 8 ? mount_count : 8;
        for (int i = 0; i < shown_mounts; ++i) {
            const auto& mount = mounted_filesystems[i];
            const bool read_access =
                ::access(mount.f_mntonname, R_OK | X_OK) == 0;
            const bool write_access =
                (mount.f_flags & MNT_RDONLY) == 0 &&
                ::access(mount.f_mntonname, W_OK) == 0;
            const int written = std::snprintf(
                mount_summary + mount_summary_size,
                sizeof(mount_summary) - mount_summary_size,
                "%.80s [%.15s] %s, read:%s write:%s\n",
                mount.f_mntonname, mount.f_fstypename,
                (mount.f_flags & MNT_RDONLY) ? "read-only" : "read-write",
                read_access ? "yes" : "no",
                write_access ? "yes" : "no");
            if (written < 0) break;
            const auto remaining = sizeof(mount_summary) - mount_summary_size;
            if (static_cast<std::size_t>(written) >= remaining) {
                mount_summary_size = sizeof(mount_summary) - 1;
                break;
            }
            mount_summary_size += static_cast<std::size_t>(written);
        }
        if (mount_count > shown_mounts &&
            mount_summary_size < sizeof(mount_summary) - 1) {
            std::snprintf(mount_summary + mount_summary_size,
                          sizeof(mount_summary) - mount_summary_size,
                          "... and %d more mount points", mount_count - shown_mounts);
        }
        if (mount_count == 0) {
            std::snprintf(mount_summary, sizeof(mount_summary),
                          "No mounted filesystems were reported.");
        }
    }

    if (usbctl_exists && usb_dir_exists && usb_dir_is_directory &&
        usbctl_readable && usb_dir_readable) {
        libusb20_backend* backend = libusb20_be_alloc_ugen20();
        if (backend != nullptr) {
            for (libusb20_device* device =
                     libusb20_be_device_foreach(backend, nullptr);
                 device != nullptr;
                 device = libusb20_be_device_foreach(backend, device)) {
                ++device_count;
                if (libusb20_dev_get_mode(device) != LIBUSB20_MODE_HOST) {
                    continue;
                }
                ++host_device_count;

                libusb20_config* config = libusb20_dev_alloc_config(device, 0);
                if (config != nullptr) {
                    ++config_readable_count;
                    if (has_mtp_bulk_interface(*config)) {
                        ++mtp_candidate_count;
                    }
                    std::free(config);
                }
            }
            libusb20_be_free(backend);
        }
    }

    bool endpoint_transport_open = false;
    bool mtp_session_open = false;
    bool device_info_ok = false;
    bool storage_ids_ok = false;
    bool storage_info_ok = false;
    bool root_listing_ok = false;
    std::size_t device_info_bytes = 0;
    std::size_t storage_count = 0;
    std::size_t root_entry_count = 0;
    unsigned long long storage_capacity_mib = 0;
    unsigned long long storage_free_mib = 0;
    std::string usb_open_error;
    std::string mtp_error;

    mtp_explorer::Ps5UgenMtpTransport transport_adapter;
    mtp_explorer::Status usb_open = transport_adapter.open_first_mtp_device();
    if (usb_open.ok()) {
        endpoint_transport_open = true;
        mtp_explorer::MtpSession session(transport_adapter.transport());
        const mtp_explorer::Status session_status = session.open();
        if (session_status.ok()) {
            mtp_session_open = true;

            std::vector<std::uint8_t> device_info;
            const mtp_explorer::Status device_info_status =
                session.get_device_info_data(device_info);
            device_info_ok = device_info_status.ok();
            device_info_bytes = device_info.size();

            if (device_info_ok) {
                std::vector<std::uint8_t> storage_ids_data;
                const mtp_explorer::Status storage_ids_status =
                    session.get_storage_ids_data(storage_ids_data);
                if (storage_ids_status.ok()) {
                    std::vector<std::uint32_t> storage_ids;
                    const mtp_explorer::Status parse_status =
                        mtp_explorer::parse_mtp_storage_ids(
                            storage_ids_data.data(), storage_ids_data.size(), storage_ids);
                    if (parse_status.ok()) {
                        storage_ids_ok = true;
                        storage_count = storage_ids.size();

                        if (!storage_ids.empty()) {
                            std::vector<mtp_explorer::FileEntry> root_entries;
                            const mtp_explorer::Status root_status =
                                session.list_directory(storage_ids.front(), 0, root_entries);
                            root_listing_ok = root_status.ok();
                            root_entry_count = root_entries.size();
                            if (!root_status.ok()) {
                                mtp_error = root_status.message;
                            }

                            std::vector<std::uint8_t> storage_info_data;
                            const mtp_explorer::Status storage_status =
                                session.get_storage_info_data(
                                    storage_ids.front(), storage_info_data);
                            if (storage_status.ok()) {
                                mtp_explorer::MtpStorageInfo storage_info;
                                const mtp_explorer::Status storage_parse_status =
                                    mtp_explorer::parse_mtp_storage_info(
                                        storage_info_data.data(),
                                        storage_info_data.size(), storage_info);
                                if (storage_parse_status.ok()) {
                                    storage_info_ok = true;
                                    storage_capacity_mib =
                                        static_cast<unsigned long long>(
                                            storage_info.max_capacity / (1024ULL * 1024ULL));
                                    storage_free_mib =
                                        static_cast<unsigned long long>(
                                            storage_info.free_space_in_bytes / (1024ULL * 1024ULL));
                                } else {
                                    mtp_error = storage_parse_status.message;
                                }
                            } else {
                                mtp_error = storage_status.message;
                            }
                        }
                    } else {
                        mtp_error = parse_status.message;
                    }
                } else {
                    mtp_error = storage_ids_status.message;
                }
            } else {
                mtp_error = device_info_status.message;
            }

            (void)session.close();
        } else {
            mtp_error = session_status.message;
        }
    } else {
        usb_open_error = usb_open.message;
    }
    transport_adapter.close();

    NotificationRequest request {};
    std::snprintf(
        request.message,
        sizeof(request.message),
        "PS5 MTP Explorer diagnostic\n"
        "/dev/usbctl: %s (%s)\n"
        "/dev/usb: %s, dir: %s, access: %s\n"
        "UGEN: %zu devices, %zu host, %zu configs\n"
        "MTP descriptor candidates: %zu\n"
        "Mounts: %d (showing up to 8)\n%s\n"
        "Bulk endpoints opened: %s\n"
        "MTP session: %s, DeviceInfo: %s (%zu bytes)\n"
        "StorageIDs: %s (%zu), StorageInfo: %s\n"
        "Root listing: %s (%zu entries)\n"
        "First storage: %llu MiB total, %llu MiB free\n"
        "No phone file contents were read or written. Error: %.220s",
        usbctl_exists ? "present" : "missing",
        usbctl_readable ? "readable" : "not readable",
        usb_dir_exists ? "present" : "missing",
        usb_dir_is_directory ? "yes" : "no",
        usb_dir_readable ? "yes" : "no",
        device_count,
        host_device_count,
        config_readable_count,
        mtp_candidate_count,
        mount_count,
        mount_summary,
        endpoint_transport_open ? "yes" : "no",
        mtp_session_open ? "yes" : "no",
        device_info_ok ? "OK" : "failed",
        device_info_bytes,
        storage_ids_ok ? "OK" : "failed",
        storage_count,
        storage_info_ok ? "OK" : "failed",
        root_listing_ok ? "OK" : "failed",
        root_entry_count,
        storage_capacity_mib,
        storage_free_mib,
        mtp_error.empty() ? usb_open_error.c_str() : mtp_error.c_str());

    // Write only to a writable USB mass-storage mount (/dev/daN*).
    // The notification remains the fallback if no safe target is available.
    const std::string report_path = save_report_to_usb(request.message);
    const char* save_line = report_path.empty()
        ? "\nReport file: not saved (no writable USB mass-storage mount)."
        : "\nReport file: saved to USB root.";
    const std::size_t used = std::strlen(request.message);
    if (used < sizeof(request.message) - 1) {
        std::strncat(request.message, save_line, sizeof(request.message) - used - 1);
    }

    return sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}
