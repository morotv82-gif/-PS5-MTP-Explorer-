#include "ps5_usb_mtp_connection.hpp"

#include "mtp_explorer/mtp_wire_browser.hpp"
#include "mtp_explorer/mtp_wire_file_system_provider.hpp"

#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace {
constexpr std::size_t kStorageCapacity = 1024;
constexpr std::size_t kObjectCapacity = 65536;
constexpr std::size_t kDatasetCapacity = 16 * 1024;
constexpr std::size_t kDiagnosticPageSize = 16;

std::uint32_t storage_ids[kStorageCapacity]{};
std::uint32_t object_handles[kObjectCapacity]{};
std::uint8_t dataset_memory[kDatasetCapacity]{};
mtp_explorer::MtpWireBrowser browser{};
}

int main() {
    std::printf("\nPS5 MTP Explorer - USB/MTP diagnostic payload\n");
    std::printf("Scanning bounded USB device range...\n");

    Ps5UsbMtpConnection connection{};
    const int open_error = ps5_usb_mtp_connection_open(
        &connection, 8, 16, 64 * 1024,
        16 * 1024 * 1024);
    if (open_error != 0) {
        std::printf("USB/MTP connection failed: errno=%d\n", open_error);
        return 10;
    }
    std::printf("MTP session opened on %s\n", connection.device.device_path);
    std::printf("  USB VID:PID %04x:%04x class=%02x/%02x/%02x\n",
                connection.device.vendor_id, connection.device.product_id,
                connection.device.device_class,
                connection.device.device_subclass,
                connection.device.device_protocol);
    std::printf("  Configuration=%d interface=%d index=%d claim_ioctl=%s\n",
                connection.device.configuration_index,
                connection.device.interface_number,
                connection.device.interface_index,
                connection.device.claimed ? "ioctl-success" : "unsupported-or-not-claimed");
    std::printf("  Bulk IN=0x%02x (%u-byte max packet), OUT=0x%02x (%u-byte max packet)\n",
                connection.device.bulk_in_endpoint,
                connection.device.bulk_in_max_packet_size,
                connection.device.bulk_out_endpoint,
                connection.device.bulk_out_max_packet_size);

    mtp_explorer::MtpWireStatus wire = mtp_explorer::mtp_wire_browser_init(
        &browser, &connection.session,
        storage_ids, kStorageCapacity,
        object_handles, kObjectCapacity,
        dataset_memory, kDatasetCapacity);
    if (!wire.ok()) {
        std::printf("Browser initialization failed: code=%u\n",
                    static_cast<unsigned>(wire.error));
        (void)ps5_usb_mtp_connection_close(&connection);
        return 11;
    }

    mtp_explorer::MtpWireFileSystemProvider provider(browser);
    std::vector<mtp_explorer::StorageRoot> roots;
    const mtp_explorer::Status root_status = provider.enumerate_roots(roots);
    if (!root_status.ok()) {
        std::printf("Storage enumeration failed: code=%u message=%s\n",
                    static_cast<unsigned>(root_status.code),
                    root_status.message.c_str());
        (void)ps5_usb_mtp_connection_close(&connection);
        return 12;
    }

    std::printf("Storage roots: %zu\n", roots.size());
    for (const auto& root : roots) {
        std::printf("\n[%s] %s writable=%s\n", root.id.c_str(),
                    root.display_name.c_str(), root.writable ? "yes" : "no");
        const unsigned long parsed = std::strtoul(root.id.c_str(), nullptr, 10);
        wire = mtp_explorer::mtp_wire_browser_open_storage(
            &browser, static_cast<std::uint32_t>(parsed));
        if (!wire.ok()) {
            std::printf("  Open storage failed: code=%u\n",
                        static_cast<unsigned>(wire.error));
            continue;
        }
        std::printf("  Objects in root: %zu\n", browser.object_count);
        mtp_explorer::MtpWireBrowserEntry page[kDiagnosticPageSize]{};
        std::size_t written = 0;
        wire = mtp_explorer::mtp_wire_browser_get_page(
            &browser, 0, page, kDiagnosticPageSize, &written);
        if (!wire.ok()) {
            std::printf("  Root listing failed: code=%u\n",
                        static_cast<unsigned>(wire.error));
            continue;
        }
        for (std::size_t i = 0; i < written; ++i) {
            const auto& entry = page[i];
            std::printf("  %c %s", entry.is_directory ? 'D' : 'F',
                        entry.filename);
            if (!entry.metadata_valid) {
                std::printf(" [metadata unavailable]");
            } else if (entry.size_known) {
                std::printf(" (%u bytes)", entry.size_bytes);
            } else if (!entry.is_directory) {
                std::printf(" (size unknown)");
            }
            std::printf("\n");
        }
        if (browser.object_count > written)
            std::printf("  ... %zu more entries not printed\n",
                        browser.object_count - written);
    }

    const int close_error = ps5_usb_mtp_connection_close(&connection);
    if (close_error != 0) {
        std::printf("\nMTP close returned errno=%d\n", close_error);
        return 13;
    }
    std::printf("\nDiagnostic completed; MTP session closed cleanly.\n");
    return 0;
}
