#include "mtp_explorer/mtp_wire_file_system_provider.hpp"
#include "mtp_explorer/mtp_object_info.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <fcntl.h>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <vector>
#include <unistd.h>

using namespace mtp_explorer;

namespace {
constexpr uint32_t kStorageId = 0x11223344u;
constexpr uint32_t kFileHandle = 7u;
constexpr uint32_t kRootParent = 0xffffffffu;
constexpr uint16_t kResponseOk = 0x2001;
constexpr uint16_t kResponseGeneralError = 0x2002;
constexpr uint16_t kResponseOperationNotSupported = 0x2005;
constexpr uint16_t kContainerCommand = 1;
constexpr uint16_t kContainerData = 2;
constexpr uint16_t kContainerResponse = 3;

uint16_t get_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) |
           static_cast<uint16_t>(static_cast<uint16_t>(p[1]) << 8);
}
uint32_t get_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
void put_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}
void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    put_u16(out, static_cast<uint16_t>(v));
    put_u16(out, static_cast<uint16_t>(v >> 16));
}
void put_u64(std::vector<uint8_t>& out, uint64_t v) {
    put_u32(out, static_cast<uint32_t>(v));
    put_u32(out, static_cast<uint32_t>(v >> 32));
}
void put_mtp_string(std::vector<uint8_t>& out, const std::string& value) {
    assert(value.size() < 255);
    out.push_back(static_cast<uint8_t>(value.size() + 1));
    for (unsigned char ch : value) {
        out.push_back(ch);
        out.push_back(0);
    }
    out.push_back(0);
    out.push_back(0);
}
void put_container(std::vector<uint8_t>& out, uint16_t type, uint16_t code,
                   uint32_t transaction, const uint8_t* payload, size_t size) {
    const uint32_t length = static_cast<uint32_t>(kMtpContainerHeaderSize + size);
    uint8_t header[kMtpContainerHeaderSize]{};
    assert(encode_mtp_container_header(
        {length, static_cast<MtpContainerType>(type), code, transaction},
        header, sizeof(header), UINT32_MAX));
    out.insert(out.end(), header, header + sizeof(header));
    if (size) out.insert(out.end(), payload, payload + size);
}
std::vector<uint8_t> storage_info_dataset() {
    std::vector<uint8_t> out;
    put_u16(out, 3); put_u16(out, 2); put_u16(out, 0);
    put_u64(out, 16ull * 1024 * 1024 * 1024);
    put_u64(out, 8ull * 1024 * 1024 * 1024);
    put_u32(out, 1000);
    put_mtp_string(out, "Phone storage");
    put_mtp_string(out, "Internal");
    return out;
}
std::vector<uint8_t> object_info_dataset(const std::string& filename,
                                         uint32_t file_size) {
    std::vector<uint8_t> out;
    put_u32(out, kStorageId);
    put_u16(out, 0x3000); // Undefined / generic file
    put_u16(out, 0);      // Protection status
    put_u32(out, file_size);
    put_u16(out, 0);      // Thumbnail format
    put_u32(out, 0); put_u32(out, 0); put_u32(out, 0);
    put_u32(out, 0); put_u32(out, 0); put_u32(out, 0);
    put_u32(out, kRootParent);
    put_u16(out, 0); put_u32(out, 0); put_u32(out, 0);
    put_mtp_string(out, filename);
    put_mtp_string(out, "");
    put_mtp_string(out, "");
    put_mtp_string(out, "");
    return out;
}

class MtpDeviceSimulator {
public:
    std::vector<uint8_t> file_bytes{
        'P','S','5','-','M','T','P','-','S','I','M','U','L','A','T','O','R'
    };
    size_t max_read_chunk{7};
    size_t max_write_chunk{5};
    size_t commands_seen{0};
    size_t open_session_count{0};
    size_t close_session_count{0};
    size_t get_storage_ids_count{0};
    size_t get_storage_info_count{0};
    size_t get_object_handles_count{0};
    size_t get_object_info_count{0};
    size_t get_object_count{0};
    size_t send_object_info_count{0};
    size_t send_object_count{0};
    size_t delete_object_count{0};
    bool reject_next_send_object{false};
    bool disconnect_during_next_send_object{false};
    bool disconnected{false};
    size_t total_host_bytes{0};
    size_t fail_after_host_bytes{static_cast<size_t>(-1)};
    std::vector<uint8_t> uploaded_file_bytes;
    uint32_t uploaded_object_handle{0};
    uint32_t pending_send_info_transaction{0};
    std::string uploaded_filename;
    uint32_t uploaded_declared_size{0};

    int read(uint8_t* output, uint32_t capacity, uint32_t* transferred) {
        if (!output || !transferred) return 22;
        if (disconnected) return 19;
        const size_t remaining = device_to_host_.size() - response_offset_;
        if (!remaining) { *transferred = 0; return 11; }
        const size_t count = std::min({remaining, static_cast<size_t>(capacity),
                                       max_read_chunk});
        std::copy_n(device_to_host_.data() + response_offset_, count, output);
        response_offset_ += count;
        *transferred = static_cast<uint32_t>(count);
        compact_response_queue();
        return 0;
    }

    int write(const uint8_t* input, uint32_t size, uint32_t* transferred) {
        if ((!input && size) || !transferred) return 22;
        if (disconnected || total_host_bytes >= fail_after_host_bytes) {
            disconnected = true;
            *transferred = 0;
            return 19; // ENODEV: simulated USB disconnect.
        }
        const size_t count = std::min(static_cast<size_t>(size), max_write_chunk);
        host_to_device_.insert(host_to_device_.end(), input, input + count);
        total_host_bytes += count;
        *transferred = static_cast<uint32_t>(count);
        return process_complete_containers();
    }

    void reconnect_transport() {
        // A new USB transport generation starts with empty bulk pipes. Keep
        // device-side objects intact so tests can model stale MTP handles.
        host_to_device_.clear();
        device_to_host_.clear();
        response_offset_ = 0;
        disconnected = false;
        fail_after_host_bytes = static_cast<size_t>(-1);
    }

private:
    std::vector<uint8_t> host_to_device_;
    std::vector<uint8_t> device_to_host_;
    size_t response_offset_{0};

    void compact_response_queue() {
        if (response_offset_ == device_to_host_.size()) {
            device_to_host_.clear();
            response_offset_ = 0;
        }
    }
    void respond(uint32_t transaction, uint16_t code = kResponseOk) {
        put_container(device_to_host_, kContainerResponse, code,
                      transaction, nullptr, 0);
    }
    void respond_params(uint32_t transaction, uint16_t code,
                        const uint32_t* params, size_t count) {
        std::vector<uint8_t> payload;
        for (size_t i = 0; i < count; ++i) put_u32(payload, params[i]);
        put_container(device_to_host_, kContainerResponse, code,
                      transaction, payload.data(), payload.size());
    }
    void data_response(uint16_t operation, uint32_t transaction,
                       const std::vector<uint8_t>& dataset) {
        put_container(device_to_host_, kContainerData, operation, transaction,
                      dataset.data(), dataset.size());
        respond(transaction);
    }
    int process_complete_containers() {
        while (host_to_device_.size() >= kMtpContainerHeaderSize) {
            const uint32_t length = get_u32(host_to_device_.data());
            if (length < kMtpContainerHeaderSize || length > 32u * 1024u * 1024u)
                return 71;
            if (host_to_device_.size() < length) return 0;
            const uint16_t type = get_u16(host_to_device_.data() + 4);
            const uint16_t code = get_u16(host_to_device_.data() + 6);
            const uint32_t transaction = get_u32(host_to_device_.data() + 8);
            if (type == kContainerData) {
                if (code == 0x100c && pending_send_info_transaction == transaction) {
                    // SendObjectInfo has a DATA phase followed by a three-parameter response.
                    if (length <= kMtpContainerHeaderSize) return 71;
                    MtpObjectInfo uploaded_info{};
                    const uint8_t* dataset = host_to_device_.data() + kMtpContainerHeaderSize;
                    const size_t dataset_size = length - kMtpContainerHeaderSize;
                    if (!parse_mtp_object_info(dataset, dataset_size, uploaded_info).ok() ||
                        uploaded_info.storage_id != kStorageId ||
                        uploaded_info.parent_object != kRootParent)
                        return 71;
                    uploaded_filename = uploaded_info.filename;
                    uploaded_declared_size = uploaded_info.compressed_size;
                    uploaded_object_handle = 9;
                    const uint32_t params[] = {kStorageId, kRootParent,
                                               uploaded_object_handle};
                    respond_params(transaction, kResponseOk, params, 3);
                    pending_send_info_transaction = 0;
                } else if (code == 0x100d && uploaded_object_handle != 0) {
                    uploaded_file_bytes.assign(
                        host_to_device_.begin() + kMtpContainerHeaderSize,
                        host_to_device_.begin() + length);
                    ++send_object_count;
                    if (reject_next_send_object) {
                        reject_next_send_object = false;
                        uploaded_file_bytes.clear();
                        respond(transaction, kResponseGeneralError);
                    } else {
                        respond(transaction);
                    }
                } else {
                    return 71;
                }
                host_to_device_.erase(host_to_device_.begin(),
                                      host_to_device_.begin() + length);
                continue;
            }
            if (type != kContainerCommand) return 71;
            ++commands_seen;
            switch (code) {
            case 0x1002: // OpenSession
                ++open_session_count;
                respond(transaction);
                break;
            case 0x1003: // CloseSession
                ++close_session_count;
                respond(transaction);
                break;
            case 0x1004: { // GetStorageIDs
                ++get_storage_ids_count;
                std::vector<uint8_t> dataset;
                put_u32(dataset, 1);
                put_u32(dataset, kStorageId);
                data_response(code, transaction, dataset);
                break;
            }
            case 0x1005: // GetStorageInfo
                ++get_storage_info_count;
                data_response(code, transaction, storage_info_dataset());
                break;
            case 0x1007: { // GetObjectHandles
                ++get_object_handles_count;
                std::vector<uint8_t> dataset;
                put_u32(dataset, 1);
                put_u32(dataset, kFileHandle);
                data_response(code, transaction, dataset);
                break;
            }
            case 0x1008: // GetObjectInfo
                ++get_object_info_count;
                data_response(code, transaction,
                    object_info_dataset("simulated-save.dat",
                                        static_cast<uint32_t>(file_bytes.size())));
                break;
            case 0x1009: // GetObject
                ++get_object_count;
                data_response(code, transaction, file_bytes);
                break;
            case 0x1001: // GetDeviceInfo: unsupported serial lookup is non-fatal to uploads.
                respond(transaction, kResponseOperationNotSupported);
                break;
            case 0x100c: // SendObjectInfo command; DATA container follows.
                ++send_object_info_count;
                pending_send_info_transaction = transaction;
                break;
            case 0x100d: // SendObject command; DATA container follows.
                if (disconnect_during_next_send_object) {
                    disconnect_during_next_send_object = false;
                    // Stop partway through the following DATA container,
                    // leaving a device-side incomplete object behind.
                    fail_after_host_bytes = total_host_bytes +
                        kMtpContainerHeaderSize + 4;
                }
                break;
            case 0x100b: // DeleteObject: used to clean up a rejected upload.
                ++delete_object_count;
                uploaded_object_handle = 0;
                uploaded_file_bytes.clear();
                respond(transaction);
                break;
            default:
                respond(transaction, kResponseOperationNotSupported);
                break;
            }
            host_to_device_.erase(host_to_device_.begin(),
                                  host_to_device_.begin() + length);
        }
        return 0;
    }
};

int simulator_read(void* context, uint8_t* output, uint32_t capacity,
                   uint32_t* transferred) {
    return static_cast<MtpDeviceSimulator*>(context)->read(output, capacity, transferred);
}
int simulator_write(void* context, const uint8_t* input, uint32_t size,
                    uint32_t* transferred) {
    return static_cast<MtpDeviceSimulator*>(context)->write(input, size, transferred);
}
} // namespace

int main() {
    MtpDeviceSimulator device;
    MtpWireSession session{};
    mtp_wire_session_init(&session,
        {&device, simulator_write, simulator_read});
    assert(mtp_wire_session_open(&session).ok());
    assert(session.is_open && !session.poisoned);
    assert(device.open_session_count == 1);

    uint32_t storage_ids[4]{};
    uint32_t object_handles[16]{};
    uint8_t dataset_memory[4096]{};
    MtpWireBrowser browser{};
    assert(mtp_wire_browser_init(&browser, &session, storage_ids, 4,
        object_handles, 16, dataset_memory, sizeof(dataset_memory)).ok());

    MtpWireFileSystemProvider provider(browser);
    std::vector<StorageRoot> roots;
    assert(provider.enumerate_roots(roots).ok());
    assert(roots.size() == 1);
    assert(roots[0].id == "287454020");
    assert(roots[0].display_name == "Internal");
    assert(roots[0].writable);

    std::vector<FileEntry> entries;
    assert(provider.list_directory(roots[0].id, "", entries).ok());
    assert(entries.size() == 1);
    assert(entries[0].name == "simulated-save.dat");
    assert(entries[0].readable && entries[0].size_known);
    assert(entries[0].size_bytes == device.file_bytes.size());

    std::unique_ptr<FileReader> reader;
    assert(provider.open_read(roots[0].id, "simulated-save.dat", reader).ok());
    assert(reader != nullptr);
    uint8_t output[64]{};
    size_t bytes_read = 0;
    assert(reader->read(output, sizeof(output), bytes_read).ok());
    assert(bytes_read == device.file_bytes.size());
    assert(std::equal(device.file_bytes.begin(), device.file_bytes.end(), output));
    assert(reader->read(output, sizeof(output), bytes_read).ok());
    assert(bytes_read == 0);
    reader.reset();

    // Exercise streamed download of a larger object using bounded caller
    // buffers and short transport reads, then compare every received byte.
    std::vector<uint8_t> large_download_bytes(256u * 1024u);
    for (size_t i = 0; i < large_download_bytes.size(); ++i)
        large_download_bytes[i] = static_cast<uint8_t>((i * 19u + 23u) & 0xffu);
    device.file_bytes = large_download_bytes;
    device.max_read_chunk = 4096;
    std::unique_ptr<FileReader> large_reader;
    assert(provider.open_read(roots[0].id, "simulated-save.dat", large_reader).ok());
    std::vector<uint8_t> downloaded_bytes;
    downloaded_bytes.reserve(large_download_bytes.size());
    uint8_t download_buffer[8192]{};
    for (;;) {
        size_t count = 0;
        assert(large_reader->read(download_buffer, sizeof(download_buffer), count).ok());
        if (count == 0) break;
        downloaded_bytes.insert(downloaded_bytes.end(), download_buffer,
                                download_buffer + count);
    }
    assert(downloaded_bytes == large_download_bytes);
    large_reader.reset();
    device.file_bytes = {'P','S','5','-','M','T','P','-','S','I','M','U','L','A','T','O','R'};
    device.max_read_chunk = 7;

    // Upload a second file through the production AtomicFileWriter path.
    const std::vector<uint8_t> upload_bytes{
        'U','P','L','O','A','D','-','O','K'
    };
    std::unique_ptr<AtomicFileWriter> upload_writer;
    assert(provider.create_atomic_writer(roots[0].id, upload_writer).ok());
    assert(upload_writer != nullptr);
    assert(upload_writer->begin("roundtrip-upload.bin",
                                upload_bytes.size(), false).ok());
    size_t upload_written = 0;
    assert(upload_writer->write(upload_bytes.data(), upload_bytes.size(),
                                upload_written).ok());
    assert(upload_written == upload_bytes.size());
    assert(upload_writer->commit().ok());
    assert(device.send_object_info_count == 1);
    assert(device.send_object_count == 1);
    assert(device.uploaded_filename == "roundtrip-upload.bin");
    assert(device.uploaded_declared_size == upload_bytes.size());
    assert(device.uploaded_file_bytes == upload_bytes);

    // Zero-length files still require a valid SendObject data container and response.
    std::unique_ptr<AtomicFileWriter> empty_upload_writer;
    assert(provider.create_atomic_writer(roots[0].id, empty_upload_writer).ok());
    assert(empty_upload_writer->begin("empty-upload.bin", 0, false).ok());
    assert(empty_upload_writer->commit().ok());
    assert(device.send_object_info_count == 2);
    assert(device.send_object_count == 2);
    assert(device.uploaded_filename == "empty-upload.bin");
    assert(device.uploaded_declared_size == 0);
    assert(device.uploaded_file_bytes.empty());

    // Exercise a non-trivial payload across multiple transport writes. A
    // deterministic pattern makes byte-for-byte verification independent of
    // host endianness and catches truncation/reordering in the upload path.
    std::vector<uint8_t> large_upload_bytes(256u * 1024u);
    for (size_t i = 0; i < large_upload_bytes.size(); ++i)
        large_upload_bytes[i] = static_cast<uint8_t>((i * 37u + 11u) & 0xffu);
    device.max_write_chunk = 4096;
    std::unique_ptr<AtomicFileWriter> large_upload_writer;
    assert(provider.create_atomic_writer(roots[0].id, large_upload_writer).ok());
    assert(large_upload_writer->begin("large-roundtrip-upload.bin",
        large_upload_bytes.size(), false).ok());
    size_t large_upload_written = 0;
    assert(large_upload_writer->write(large_upload_bytes.data(),
        large_upload_bytes.size(), large_upload_written).ok());
    assert(large_upload_written == large_upload_bytes.size());
    assert(large_upload_writer->commit().ok());
    assert(device.uploaded_filename == "large-roundtrip-upload.bin");
    assert(device.uploaded_declared_size == large_upload_bytes.size());
    assert(device.uploaded_file_bytes == large_upload_bytes);
    device.max_write_chunk = 5;

    // A well-formed device rejection after SendObject must trigger remote cleanup.
    device.reject_next_send_object = true;
    std::unique_ptr<AtomicFileWriter> rejected_upload_writer;
    assert(provider.create_atomic_writer(roots[0].id, rejected_upload_writer).ok());
    assert(rejected_upload_writer->begin("rejected-upload.bin",
                                         upload_bytes.size(), false).ok());
    upload_written = 0;
    assert(rejected_upload_writer->write(upload_bytes.data(), upload_bytes.size(),
                                         upload_written).ok());
    assert(upload_written == upload_bytes.size());
    const Status rejected_upload_status = rejected_upload_writer->commit();
    assert(!rejected_upload_status.ok());
    assert(rejected_upload_status.code == ErrorCode::ProtocolError);
    assert(device.delete_object_count == 1);
    assert(device.uploaded_object_handle == 0);
    assert(!provider.has_pending_upload_cleanup());
    assert(!session.poisoned);

    // Disconnect in the middle of SendObject's DATA phase. The remote object
    // was created by SendObjectInfo, but its payload is incomplete and the
    // transaction stream cannot be trusted after the USB transport is lost.
    device.disconnect_during_next_send_object = true;
    std::unique_ptr<AtomicFileWriter> interrupted_upload_writer;
    assert(provider.create_atomic_writer(roots[0].id, interrupted_upload_writer).ok());
    assert(interrupted_upload_writer->begin("interrupted-upload.bin",
                                            upload_bytes.size(), false).ok());
    upload_written = 0;
    assert(interrupted_upload_writer->write(upload_bytes.data(), upload_bytes.size(),
                                            upload_written).ok());
    const Status interrupted_status = interrupted_upload_writer->commit();
    assert(!interrupted_status.ok());
    assert(session.poisoned && session.is_open);
    assert(provider.has_pending_upload_cleanup());
    assert(device.disconnected);
    assert(device.uploaded_object_handle == 9);

    // Reconnect creates a fresh MTP session. The old object handle belongs to
    // the previous transport generation, so automatic DeleteObject is unsafe:
    // firmware may have reused that handle. Require explicit review and retire
    // the stale cleanup record without sending DeleteObject to the new session.
    mtp_wire_session_transport_lost(&session);
    device.reconnect_transport();
    mtp_wire_session_init(&session, {&device, simulator_write, simulator_read});
    assert(mtp_wire_session_open(&session).ok());
    provider.reset_device_identity_cache();
    assert(provider.pending_cleanup_confirmation_required());
    const size_t deletes_before_stale_handle_review = device.delete_object_count;
    provider.authorize_pending_upload_cleanup();
    assert(provider.retry_pending_upload_cleanup().ok());
    assert(!provider.has_pending_upload_cleanup());
    assert(device.delete_object_count == deletes_before_stale_handle_review);
    assert(!session.poisoned);
    assert(mtp_wire_session_close(&session).ok());

    assert(device.get_storage_ids_count == 1);
    assert(device.get_storage_info_count >= 3);
    assert(device.get_object_handles_count >= 2);
    assert(device.get_object_info_count >= 2);
    assert(device.get_object_count == 2); // Small and 256 KiB streamed downloads.
    assert(!session.poisoned);
    assert(mtp_wire_session_close(&session).ok());
    assert(device.close_session_count == 1);
    assert(!session.is_open && !session.poisoned);

    // Full process-restart recovery: persist an interrupted upload, destroy
    // the provider/journal objects without cleanup, then recreate them against
    // the same durable directory and a newly opened MTP session.
    char journal_directory_template[] = "/tmp/mtp-simulator-restart-XXXXXX";
    char* journal_directory = ::mkdtemp(journal_directory_template);
    assert(journal_directory != nullptr);
    const int journal_directory_fd =
        ::open(journal_directory, O_RDONLY | O_DIRECTORY);
    assert(journal_directory_fd >= 0);
    MtpDeviceSimulator restart_device;
    uint32_t restart_object_handle = 0;
    {
        PendingUploadJournal journal(journal_directory_fd);
        MtpWireSession restart_session{};
        mtp_wire_session_init(&restart_session,
            {&restart_device, simulator_write, simulator_read});
        assert(mtp_wire_session_open(&restart_session).ok());

        uint32_t restart_storage_ids[4]{};
        uint32_t restart_object_handles[16]{};
        uint8_t restart_dataset_memory[4096]{};
        MtpWireBrowser restart_browser{};
        assert(mtp_wire_browser_init(&restart_browser, &restart_session,
            restart_storage_ids, 4, restart_object_handles, 16,
            restart_dataset_memory, sizeof(restart_dataset_memory)).ok());
        MtpWireFileSystemProvider restart_provider(
            restart_browser, &journal, true);
        std::vector<StorageRoot> restart_roots;
        assert(restart_provider.enumerate_roots(restart_roots).ok());
        assert(restart_roots.size() == 1);

        restart_device.disconnect_during_next_send_object = true;
        std::unique_ptr<AtomicFileWriter> restart_writer;
        assert(restart_provider.create_atomic_writer(
            restart_roots[0].id, restart_writer).ok());
        assert(restart_writer->begin("process-restart-interrupted.bin",
            upload_bytes.size(), false).ok());
        upload_written = 0;
        assert(restart_writer->write(upload_bytes.data(), upload_bytes.size(),
            upload_written).ok());
        const Status restart_interrupted_status = restart_writer->commit();
        assert(!restart_interrupted_status.ok());
        assert(restart_session.poisoned);
        assert(restart_provider.has_pending_upload_cleanup());
        assert(restart_device.disconnected);
        restart_object_handle = restart_device.uploaded_object_handle;
        assert(restart_object_handle != 0);

        PendingUploadJournalEntry persisted_entry{};
        bool persisted_found = false;
        assert(journal.load(persisted_entry, persisted_found).ok());
        assert(persisted_found);
        assert(persisted_entry.state == PendingUploadJournalState::Pending);
        assert(persisted_entry.storage_id == kStorageId);
        assert(persisted_entry.object_handle == restart_object_handle);
    } // Simulate process termination: no provider cleanup or journal clear.

    assert(restart_device.delete_object_count == 0);
    restart_device.reconnect_transport();
    {
        PendingUploadJournal recovered_journal(journal_directory_fd);
        MtpWireSession recovered_session{};
        mtp_wire_session_init(&recovered_session,
            {&restart_device, simulator_write, simulator_read});
        assert(mtp_wire_session_open(&recovered_session).ok());

        uint32_t recovered_storage_ids[4]{};
        uint32_t recovered_object_handles[16]{};
        uint8_t recovered_dataset_memory[4096]{};
        MtpWireBrowser recovered_browser{};
        assert(mtp_wire_browser_init(&recovered_browser, &recovered_session,
            recovered_storage_ids, 4, recovered_object_handles, 16,
            recovered_dataset_memory, sizeof(recovered_dataset_memory)).ok());
        MtpWireFileSystemProvider recovered_provider(
            recovered_browser, &recovered_journal, true);
        std::vector<StorageRoot> recovered_roots;
        assert(recovered_provider.enumerate_roots(recovered_roots).ok());
        assert(recovered_roots.size() == 1);
        assert(recovered_provider.has_pending_upload_cleanup());
        assert(recovered_provider.pending_cleanup_confirmation_required());
        assert(recovered_provider.pending_upload_device_serial().empty());

        // A restored handle is never sent to DeleteObject automatically.
        const size_t deletes_before_restart_review =
            restart_device.delete_object_count;
        recovered_provider.authorize_pending_upload_cleanup();
        assert(recovered_provider.retry_pending_upload_cleanup().ok());
        assert(!recovered_provider.has_pending_upload_cleanup());
        assert(restart_device.delete_object_count == deletes_before_restart_review);

        PendingUploadJournalEntry cleared_entry{};
        bool cleared_found = false;
        assert(recovered_journal.load(cleared_entry, cleared_found).ok());
        assert(cleared_found);
        assert(cleared_entry.state == PendingUploadJournalState::Cleared);
        assert(cleared_entry.sequence == 2);
        assert(cleared_entry.storage_id == 0);
        assert(cleared_entry.object_handle == 0);
        assert(mtp_wire_session_close(&recovered_session).ok());
    }
    assert(restart_device.uploaded_object_handle == restart_object_handle);
    assert(restart_device.delete_object_count == 0);
    assert(::unlinkat(journal_directory_fd,
        ".ps5-mtp-upload-journal", 0) == 0);
    assert(::close(journal_directory_fd) == 0);
    assert(::rmdir(journal_directory) == 0);

    // Corrupt durable recovery state must stop provider operations before any
    // MTP storage enumeration, upload creation, or remote cleanup command.
    char corrupt_directory_template[] = "/tmp/mtp-simulator-corrupt-XXXXXX";
    char* corrupt_directory = ::mkdtemp(corrupt_directory_template);
    assert(corrupt_directory != nullptr);
    const int corrupt_directory_fd =
        ::open(corrupt_directory, O_RDONLY | O_DIRECTORY);
    assert(corrupt_directory_fd >= 0);
    const char truncated_record[] = "M";
    const int corrupt_journal_fd = ::openat(corrupt_directory_fd,
        ".ps5-mtp-upload-journal", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    assert(corrupt_journal_fd >= 0);
    assert(::write(corrupt_journal_fd, truncated_record,
                   sizeof(truncated_record) - 1) ==
           static_cast<ssize_t>(sizeof(truncated_record) - 1));
    assert(::fsync(corrupt_journal_fd) == 0);
    assert(::close(corrupt_journal_fd) == 0);

    MtpDeviceSimulator corrupt_device;
    PendingUploadJournal corrupt_journal(corrupt_directory_fd);
    MtpWireSession corrupt_session{};
    mtp_wire_session_init(&corrupt_session,
        {&corrupt_device, simulator_write, simulator_read});
    assert(mtp_wire_session_open(&corrupt_session).ok());
    uint32_t corrupt_storage_ids[4]{};
    uint32_t corrupt_object_handles[16]{};
    uint8_t corrupt_dataset_memory[4096]{};
    MtpWireBrowser corrupt_browser{};
    assert(mtp_wire_browser_init(&corrupt_browser, &corrupt_session,
        corrupt_storage_ids, 4, corrupt_object_handles, 16,
        corrupt_dataset_memory, sizeof(corrupt_dataset_memory)).ok());
    MtpWireFileSystemProvider corrupt_provider(
        corrupt_browser, &corrupt_journal, true);

    std::vector<StorageRoot> corrupt_roots;
    const Status corrupt_enumeration = corrupt_provider.enumerate_roots(corrupt_roots);
    assert(!corrupt_enumeration.ok());
    assert(corrupt_enumeration.code == ErrorCode::ProtocolError);
    assert(corrupt_enumeration.message.find("truncated record") != std::string::npos);
    assert(corrupt_roots.empty());

    std::unique_ptr<AtomicFileWriter> blocked_writer;
    const Status blocked_upload =
        corrupt_provider.create_atomic_writer(std::to_string(kStorageId), blocked_writer);
    assert(!blocked_upload.ok());
    assert(blocked_upload.code == ErrorCode::ProtocolError);
    assert(blocked_writer == nullptr);
    const Status blocked_cleanup = corrupt_provider.retry_pending_upload_cleanup();
    assert(!blocked_cleanup.ok());
    assert(blocked_cleanup.code == ErrorCode::ProtocolError);

    // Only OpenSession has reached the simulated device. In particular, neither
    // SendObjectInfo nor DeleteObject may be emitted using untrusted journal data.
    assert(corrupt_device.commands_seen == 1);
    assert(corrupt_device.send_object_info_count == 0);
    assert(corrupt_device.send_object_count == 0);
    assert(corrupt_device.delete_object_count == 0);
    assert(!corrupt_device.disconnected);
    assert(mtp_wire_session_close(&corrupt_session).ok());

    struct stat corrupt_journal_info{};
    assert(::fstatat(corrupt_directory_fd, ".ps5-mtp-upload-journal",
                     &corrupt_journal_info, AT_SYMLINK_NOFOLLOW) == 0);
    assert(corrupt_journal_info.st_size ==
           static_cast<off_t>(sizeof(truncated_record) - 1));
    const int verify_corrupt_fd = ::openat(corrupt_directory_fd,
        ".ps5-mtp-upload-journal", O_RDONLY | O_NOFOLLOW);
    assert(verify_corrupt_fd >= 0);
    char preserved_corrupt_record[2]{};
    assert(::read(verify_corrupt_fd, preserved_corrupt_record,
                  sizeof(preserved_corrupt_record)) == 1);
    assert(::close(verify_corrupt_fd) == 0);
    assert(preserved_corrupt_record[0] == truncated_record[0]);

    assert(::unlinkat(corrupt_directory_fd,
        ".ps5-mtp-upload-journal", 0) == 0);
    assert(::close(corrupt_directory_fd) == 0);
    assert(::rmdir(corrupt_directory) == 0);
    return 0;
}
