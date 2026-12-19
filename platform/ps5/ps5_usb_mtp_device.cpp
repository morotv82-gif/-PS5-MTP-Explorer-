#include "ps5_usb_mtp_device.h"

#include "mtp_explorer/mtp_usb_descriptor_raw.h"

#include <dev/usb/usb_ioctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

static void close_candidate(int fd, int claimed, int interface_index) {
    if (fd < 0) return;
    if (claimed) (void)ioctl(fd, USB_RELEASE_INTERFACE, &interface_index);
    (void)close(fd);
}

int ps5_usb_mtp_open_first(Ps5UsbMtpDevice* device,
                           uint8_t bus_count, uint8_t max_unit,
                           uint32_t bulk_buffer_capacity) {
    uint8_t bus;
    int last_error = ENODEV;

    if (!device || bus_count == 0 || max_unit == 0 ||
        bulk_buffer_capacity == 0 ||
        bulk_buffer_capacity > USB_FS_MAX_BUFSIZE)
        return EINVAL;

    *device = {};
    device->fd = -1;
    device->bulk.fd = -1;

    for (bus = 0; bus < bus_count; ++bus) {
        unsigned int unit;
        for (unit = 1; unit <= max_unit; ++unit) {
            char path[64];
            uint8_t descriptors[4096];
            struct usb_device_descriptor device_descriptor = {};
            struct usb_gen_descriptor full_descriptor = {};
            MtpUsbInterfaceRaw mtp_interface = {};
            int current_configuration = -1;
            int fd;
            int interface_number;
            int interface_index;
            int driver_active;
            int claimed = 0;
            int parse_result;

            const int path_length = snprintf(path, sizeof(path),
                                             "/dev/ugen%u.%u",
                                             (unsigned int)bus, unit);
            if (path_length < 0 || (size_t)path_length >= sizeof(path))
                continue;

            fd = open(path, O_RDWR | O_NONBLOCK);
            if (fd < 0) {
                if (errno != ENOENT && errno != ENXIO)
                    last_error = errno ? errno : EIO;
                continue;
            }

            if (ioctl(fd, USB_GET_DEVICE_DESC, &device_descriptor) < 0 ||
                device_descriptor.bNumConfigurations == 0 ||
                ioctl(fd, USB_GET_CONFIG, &current_configuration) < 0 ||
                current_configuration < 0 ||
                current_configuration >= device_descriptor.bNumConfigurations) {
                if (errno) last_error = errno;
                (void)close(fd);
                continue;
            }

            full_descriptor.ugd_data = descriptors;
            full_descriptor.ugd_maxlen = sizeof(descriptors);
            full_descriptor.ugd_config_index = (uint8_t)current_configuration;
            if (ioctl(fd, USB_GET_FULL_DESC, &full_descriptor) < 0 ||
                full_descriptor.ugd_actlen > sizeof(descriptors)) {
                if (errno) last_error = errno;
                (void)close(fd);
                continue;
            }

            parse_result = mtp_usb_find_interface_raw(
                descriptors, full_descriptor.ugd_actlen, &mtp_interface);
            if (parse_result != MTP_USB_DESCRIPTOR_OK) {
                (void)close(fd);
                continue;
            }

            interface_number = mtp_interface.interface_number;
            interface_index = mtp_interface.interface_index;
            driver_active = interface_index;
            if (ioctl(fd, USB_IFACE_DRIVER_ACTIVE, &driver_active) == 0) {
                (void)close(fd);
                continue;
            }
            if (errno != ENXIO && errno != ENOTTY && errno != ENOSYS) {
                last_error = errno ? errno : EIO;
                (void)close(fd);
                continue;
            }
            if (ioctl(fd, USB_CLAIM_INTERFACE, &interface_index) == 0) {
                claimed = 1;
            } else if (errno != ENOTTY && errno != ENOSYS) {
                last_error = errno ? errno : EBUSY;
                (void)close(fd);
                continue;
            }

            if (mtp_interface.alternate_setting != 0) {
                struct usb_alt_interface alternate = {};
                alternate.uai_interface_index = mtp_interface.interface_index;
                alternate.uai_alt_index = mtp_interface.alternate_setting;
                if (ioctl(fd, USB_SET_ALTINTERFACE, &alternate) < 0) {
                    last_error = errno ? errno : EIO;
                    close_candidate(fd, claimed, interface_index);
                    continue;
                }
            }

            const int bulk_error = ps5_usb_fs_bulk_init(
                &device->bulk, fd, mtp_interface.bulk_in_endpoint,
                mtp_interface.bulk_out_endpoint, bulk_buffer_capacity);
            if (bulk_error != 0) {
                last_error = bulk_error;
                close_candidate(fd, claimed, interface_index);
                device->bulk.fd = -1;
                continue;
            }

            device->fd = fd;
            device->claimed = claimed;
            device->interface_number = interface_number;
            device->interface_index = interface_index;
            device->configuration_index = current_configuration;
            // FreeBSD's uWord USB descriptor fields are two-byte arrays.
            // Decode them explicitly as little-endian USB descriptor values.
            device->vendor_id = (uint16_t)device_descriptor.idVendor[0] |
                ((uint16_t)device_descriptor.idVendor[1] << 8);
            device->product_id = (uint16_t)device_descriptor.idProduct[0] |
                ((uint16_t)device_descriptor.idProduct[1] << 8);
            device->device_class = device_descriptor.bDeviceClass;
            device->device_subclass = device_descriptor.bDeviceSubClass;
            device->device_protocol = device_descriptor.bDeviceProtocol;
            device->bulk_in_endpoint = mtp_interface.bulk_in_endpoint;
            device->bulk_out_endpoint = mtp_interface.bulk_out_endpoint;
            device->bulk_in_max_packet_size =
                mtp_interface.bulk_in_max_packet_size;
            device->bulk_out_max_packet_size =
                mtp_interface.bulk_out_max_packet_size;
            (void)snprintf(device->device_path, sizeof(device->device_path),
                           "%s", path);
            return 0;
        }
    }
    return last_error;
}

void ps5_usb_mtp_close(Ps5UsbMtpDevice* device) {
    if (!device) return;
    if (device->fd >= 0) {
        ps5_usb_fs_bulk_destroy(&device->bulk);
        close_candidate(device->fd, device->claimed,
                        device->interface_index);
    }
    *device = {};
    device->fd = -1;
    device->bulk.fd = -1;
}

int ps5_usb_mtp_bulk_read(void* context, uint8_t* buffer, uint32_t capacity,
                          uint16_t timeout_ms, uint32_t* transferred) {
    Ps5UsbMtpDevice* device = (Ps5UsbMtpDevice*)context;
    if (!device || device->fd < 0) return ENODEV;
    return ps5_usb_fs_bulk_read(&device->bulk, buffer, capacity,
                                timeout_ms, transferred);
}

int ps5_usb_mtp_bulk_write(void* context, const uint8_t* buffer, uint32_t size,
                           uint16_t timeout_ms, uint32_t* transferred) {
    Ps5UsbMtpDevice* device = (Ps5UsbMtpDevice*)context;
    if (!device || device->fd < 0) return ENODEV;
    return ps5_usb_fs_bulk_write(&device->bulk, buffer, size,
                                 timeout_ms, transferred);
}
