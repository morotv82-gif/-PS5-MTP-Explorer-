#include "mtp_explorer/mtp_wire_file_system_provider.hpp"

#include "mtp_explorer/mtp_object_info_upload.hpp"
#include "mtp_explorer/mtp_device_info.hpp"
#include "mtp_explorer/safe_path.hpp"

#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace mtp_explorer {
namespace {
constexpr size_t kPageSize = 8;
constexpr size_t kPathLookupPageSize = 1;
constexpr uint16_t kMtpResponseOk = 0x2001;
constexpr uint16_t kMtpGetDeviceInfo = 0x1001;
constexpr uint16_t kMtpSendObjectInfo = 0x100c;
constexpr size_t kMaxDeviceInfoDataset = 64 * 1024;

bool storage_is_writable(uint16_t access_capability) noexcept {
    // MTP: 0 = read/write, 1 = read-only, 2 = read/write with delete.
    return access_capability == 0 || access_capability == 2;
}

Status convert_status(MtpWireStatus status) {
    if (status.ok()) return Status::success();
    switch (status.error) {
    case MtpWireError::InvalidArgument:
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP browser request");
    case MtpWireError::NotConnected:
        return Status::failure(ErrorCode::NotConnected, "MTP device is not connected");
    case MtpWireError::IoError:
        return Status::failure(ErrorCode::IoError, "MTP transport I/O failed");
    case MtpWireError::Cancelled:
        return Status::failure(ErrorCode::Cancelled, "MTP operation cancelled");
    case MtpWireError::OutputTooSmall:
        return Status::failure(ErrorCode::ProtocolError,
            "MTP result exceeds configured caller buffer capacity; increase the storage or object-handle buffer");
    case MtpWireError::MalformedDataset:
    case MtpWireError::ProtocolError:
    case MtpWireError::SinkError:
    case MtpWireError::SourceError:
        return Status::failure(ErrorCode::ProtocolError, "MTP device returned an invalid or incomplete response");
    case MtpWireError::None:
        break;
    }
    return Status::success();
}

struct DeviceInfoSink {
    std::vector<std::uint8_t>* bytes{nullptr};
};

int append_device_info(void* opaque, const std::uint8_t* data, std::size_t size) {
    auto* sink = static_cast<DeviceInfoSink*>(opaque);
    if (!sink || !sink->bytes || (size && !data) ||
        size > kMaxDeviceInfoDataset - sink->bytes->size())
        return 1;
    if (size == 0) return 0;
    try {
        sink->bytes->insert(sink->bytes->end(), data, data + size);
    } catch (...) {
        return 1;
    }
    return 0;
}

Status read_device_serial(MtpWireSession* session, std::string& serial) {
    serial.clear();
    std::vector<std::uint8_t> dataset;
    DeviceInfoSink sink{&dataset};
    MtpWireDataResponse response{};
    const MtpWireStatus wire = mtp_wire_get_data(
        session, kMtpGetDeviceInfo, nullptr, 0,
        append_device_info, &sink, &response);
    if (!wire.ok()) return convert_status(wire);
    if (response.code != kMtpResponseOk || response.parameter_count != 0)
        return Status::failure(ErrorCode::ProtocolError,
                               "GetDeviceInfo returned an invalid response");
    MtpDeviceInfo info{};
    const Status parsed = parse_mtp_device_info(dataset.data(), dataset.size(), info);
    if (!parsed.ok()) return parsed;
    serial = info.serial_number;
    return Status::success();
}

bool parse_storage_id(const std::string& text, uint32_t& value) noexcept {
    if (text.empty()) return false;
    uint64_t parsed = 0;
    for (char ch : text) {
        if (ch < '0' || ch > '9') return false;
        parsed = parsed * 10 + static_cast<unsigned>(ch - '0');
        if (parsed > std::numeric_limits<uint32_t>::max()) return false;
    }
    value = static_cast<uint32_t>(parsed);
    return true;
}

std::string safe_display_name(const char* source, uint32_t id) {
    if (source && source[0]) {
        size_t length = 0;
        while (source[length] && length < 256) ++length;
        while (length && source[length] &&
               (static_cast<unsigned char>(source[length]) & 0xc0u) == 0x80u)
            --length;
        if (length && (static_cast<unsigned char>(source[length - 1]) & 0xc0u) == 0xc0u)
            --length;
        if (length) return std::string(source, length);
    }
    return "MTP Storage " + std::to_string(id);
}

class MtpWireObjectReader final : public FileReader {
public:
    explicit MtpWireObjectReader(MtpWireObjectRead state) noexcept : state_(state) {}
    ~MtpWireObjectReader() override { mtp_wire_object_read_abort(&state_); }

    Status read(std::uint8_t* buffer, std::size_t capacity,
                std::size_t& bytes_read) override {
        bytes_read = 0;
        if (eof_) return Status::success();
        MtpWireStatus status = mtp_wire_object_read(&state_, buffer, capacity, &bytes_read);
        if (!status.ok()) return convert_status(status);
        if (bytes_read == 0) {
            eof_ = true;
            return Status::success();
        }
        if (state_.remaining_bytes == 0) {
            status = mtp_wire_object_read_finish(&state_);
            if (!status.ok()) return convert_status(status);
            eof_ = true;
        }
        return Status::success();
    }

private:
    MtpWireObjectRead state_{};
    bool eof_{false};
};

Status find_and_enter(MtpWireBrowser& browser, const std::string& folder_name) {
    MtpWireBrowserEntry page[kPathLookupPageSize]{};
    for (size_t offset = 0; offset < browser.object_count; offset += kPathLookupPageSize) {
        size_t written = 0;
        MtpWireStatus status = mtp_wire_browser_get_page(
            &browser, offset, page, kPathLookupPageSize, &written);
        if (!status.ok()) return convert_status(status);
        for (size_t i = 0; i < written; ++i) {
            if (page[i].is_directory && folder_name == page[i].filename)
                return convert_status(mtp_wire_browser_enter_directory(&browser, page[i].handle));
        }
    }
    return Status::failure(ErrorCode::InvalidArgument, "MTP directory path does not exist");
}

// MTP has no atomic rename/publish primitive in this provider. We therefore
// spool locally first, then create the remote object only from commit(). This
// prevents failed local reads/copies from creating a partial remote file.
class MtpWireUploadWriter final : public AtomicFileWriter {
public:
    MtpWireUploadWriter(MtpWireBrowser& browser, uint32_t storage_id,
                        uint32_t& pending_storage_id,
                        uint32_t& pending_object_handle,
                        std::string& current_device_serial,
                        std::string& pending_device_serial,
                        bool& pending_cleanup_confirmation_required,
                        bool& pending_cleanup_authorized,
                        bool& pending_device_identity_verified,
                        bool& pending_upload_restored_from_journal,
                        bool& pending_upload_intent_unresolved,
                        PendingUploadJournal* journal,
                        bool require_durable_journal) noexcept
        : browser_(browser), storage_id_(storage_id),
          journal_(journal), require_durable_journal_(require_durable_journal),
          pending_storage_id_(pending_storage_id),
          pending_object_handle_(pending_object_handle),
          current_device_serial_(current_device_serial),
          pending_device_serial_(pending_device_serial),
          pending_cleanup_confirmation_required_(pending_cleanup_confirmation_required),
          pending_cleanup_authorized_(pending_cleanup_authorized),
          pending_device_identity_verified_(pending_device_identity_verified),
          pending_upload_restored_from_journal_(pending_upload_restored_from_journal),
          pending_upload_intent_unresolved_(pending_upload_intent_unresolved) {}
    ~MtpWireUploadWriter() override { abort(); }

    Status begin(const std::string& relative_path, std::uint64_t expected_size,
                 bool replace_existing) override {
        abort();
        if (replace_existing)
            return Status::failure(ErrorCode::NotImplemented,
                "Replacing an existing MTP object is not supported yet");
        const uint64_t max_object_payload =
            static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()) - kMtpContainerHeaderSize;
        if (expected_size > max_object_payload)
            return Status::failure(ErrorCode::InvalidArgument,
                "File exceeds the maximum size representable by one standard MTP data container");
        Status valid = validate_relative_path(relative_path);
        if (!valid.ok()) return valid;

        const size_t slash = relative_path.find_last_of('/');
        parent_path_ = slash == std::string::npos
            ? std::string{} : relative_path.substr(0, slash);
        filename_ = slash == std::string::npos
            ? relative_path : relative_path.substr(slash + 1);
        if (filename_.empty())
            return Status::failure(ErrorCode::InvalidArgument, "Upload filename is empty");

        spool_ = std::tmpfile();
        if (!spool_)
            return Status::failure(ErrorCode::IoError, "Unable to create temporary upload spool");
        expected_size_ = expected_size;
        written_ = 0;
        begun_ = true;
        return Status::success();
    }

    Status write(const std::uint8_t* data, std::size_t size,
                 std::size_t& bytes_written) override {
        bytes_written = 0;
        if (!begun_ || !spool_ || (size && !data))
            return Status::failure(ErrorCode::InvalidArgument, "MTP upload writer is not active");
        if (size > expected_size_ - written_)
            return Status::failure(ErrorCode::IoError, "Upload exceeds declared file size");
        if (size && std::fwrite(data, 1, size, spool_) != size)
            return Status::failure(ErrorCode::IoError, "Writing upload spool failed");
        written_ += size;
        bytes_written = size;
        return Status::success();
    }

    bool reports_commit_progress() const noexcept override { return true; }

    void set_transfer_callbacks(CancelCheck cancel_check, void* cancel_context,
                                TransferProgress progress, void* progress_context) noexcept override {
        cancel_check_ = cancel_check;
        cancel_context_ = cancel_context;
        progress_callback_ = progress;
        progress_context_ = progress_context;
    }

    Status commit() override {
        if (!begun_ || !spool_)
            return Status::failure(ErrorCode::InvalidArgument, "MTP upload writer is not active");
        if (cancel_requested())
            return Status::failure(ErrorCode::Cancelled, "MTP upload cancelled before remote object creation");
        if (require_durable_journal_ && (!journal_ || !journal_->available()))
            return Status::failure(ErrorCode::PermissionDenied,
                "Uploads are disabled because durable recovery storage is unavailable");
        if (expected_size_ > static_cast<uint64_t>(
                std::numeric_limits<uint32_t>::max()) - kMtpContainerHeaderSize)
            return Status::failure(ErrorCode::InvalidArgument,
                "Object exceeds standard MTP container limit");
        if (written_ != expected_size_)
            return Status::failure(ErrorCode::IoError, "Upload byte count differs from declared file size");
        if (std::fflush(spool_) != 0)
            return Status::failure(ErrorCode::IoError, "Flushing upload spool failed");
        std::rewind(spool_);

        if (current_device_serial_.empty()) {
            std::string serial;
            if (read_device_serial(browser_.session, serial).ok())
                current_device_serial_ = std::move(serial);
        }
        Status status = resolve_destination();
        if (!status.ok()) return status;

        MtpObjectInfoUpload info{};
        info.filename = filename_;
        info.size_bytes = expected_size_;
        info.storage_id = storage_id_;
        info.parent_object = parent_handle_;
        std::vector<std::uint8_t> dataset;
        status = build_mtp_object_info_dataset(info, dataset);
        if (!status.ok()) return status;

        // Persist intent before SendObjectInfo. If the process stops after
        // the device creates its placeholder but before returning/persisting
        // the handle, recovery still knows which destination was being created.
        if (journal_) {
            const Status intent = journal_->store_intent(storage_id_, parent_handle_,
                expected_size_, filename_, current_device_serial_);
            if (!intent.ok()) return intent;
            pending_upload_intent_unresolved_ = true;
            pending_cleanup_confirmation_required_ = true;
            pending_cleanup_authorized_ = false;
            pending_upload_restored_from_journal_ = true;
        }

        const uint32_t parameters[] = {storage_id_, parent_handle_};
        MtpWireDataResponse response{};
        MtpWireStatus wire = mtp_wire_send_data(browser_.session, kMtpSendObjectInfo,
            parameters, 2, dataset.data(), dataset.size(), &response);
        if (!wire.ok()) return convert_status(wire);
        if (response.code != kMtpResponseOk || response.parameter_count != 3 ||
            response.parameters[0] != storage_id_ ||
            response.parameters[1] != parent_handle_ || response.parameters[2] == 0 ||
            response.parameters[2] == std::numeric_limits<uint32_t>::max()) {
            pending_upload_intent_unresolved_ = journal_ != nullptr;
            pending_cleanup_confirmation_required_ = pending_upload_intent_unresolved_;
            pending_cleanup_authorized_ = false;
            pending_upload_restored_from_journal_ = pending_upload_intent_unresolved_;
            return Status::failure(ErrorCode::ProtocolError,
                "SendObjectInfo returned invalid storage, parent, or object handle; durable upload intent retained for manual review");
        }

        struct SpoolSource { std::FILE* file; };
        SpoolSource source{spool_};
        const auto read_spool = [](void* opaque, std::uint8_t* buffer,
                                   std::size_t capacity, std::size_t* produced) -> int {
            auto* input = static_cast<SpoolSource*>(opaque);
            if (!input || !input->file || !produced) return 1;
            *produced = std::fread(buffer, 1, capacity, input->file);
            return (*produced == 0 && std::ferror(input->file)) ? 1 : 0;
        };
        const uint32_t created_object_handle = response.parameters[2];
        pending_storage_id_ = storage_id_;
        pending_object_handle_ = created_object_handle;
        pending_device_serial_ = current_device_serial_;
        pending_upload_intent_unresolved_ = false;
        pending_cleanup_confirmation_required_ = false;
        pending_cleanup_authorized_ = false;
        pending_device_identity_verified_ = !current_device_serial_.empty();
        if (journal_) {
            Status persisted = journal_->store_pending(
                pending_storage_id_, pending_object_handle_, pending_device_serial_);
            if (!persisted.ok()) {
                const Status review = journal_->mark_manual_review();
                if (!review.ok()) {
                    pending_object_handle_ = 0;
                    pending_upload_intent_unresolved_ = true;
                    pending_cleanup_confirmation_required_ = true;
                    Status failure = persisted;
                    failure.message += "; remote placeholder was not deleted because a durable manual-review marker could not be saved";
                    return failure;
                }
                pending_object_handle_ = 0;
                pending_upload_intent_unresolved_ = true;
                pending_cleanup_confirmation_required_ = true;
                const MtpWireStatus cleanup =
                    mtp_wire_delete_object(browser_.session, created_object_handle);
                if (cleanup.ok()) {
                    const Status cleared = journal_->mark_cleared();
                    pending_storage_id_ = 0;
                    pending_object_handle_ = 0;
                    pending_device_serial_.clear();
                    pending_cleanup_confirmation_required_ = !cleared.ok();
                    pending_cleanup_authorized_ = false;
                    pending_device_identity_verified_ = false;
                    pending_upload_intent_unresolved_ = !cleared.ok();
                    if (!cleared.ok())
                        persisted.message += "; remote object was deleted but the intent could not be cleared from the journal";
                } else {
                    // The durable marker deliberately discards the handle:
                    // never retry DeleteObject after this attempt.
                    pending_object_handle_ = 0;
                    pending_cleanup_confirmation_required_ = true;
                    pending_upload_intent_unresolved_ = true;
                }
                Status failure = persisted;
                failure.message += cleanup.ok()
                    ? "; remote placeholder was deleted because the journal could not be saved"
                    : "; remote placeholder remains and requires manual cleanup because journal persistence failed";
                return failure;
            }
        }
        wire = mtp_wire_send_object_stream(browser_.session, expected_size_,
            read_spool, &source, &MtpWireUploadWriter::cancel_callback, this,
            progress_callback_, progress_context_);
        if (!wire.ok()) {
            // SendObjectInfo already created the remote object. Try DeleteObject
            // immediately while the session is synchronized; otherwise retain
            // the handle so the provider can retry after reconnect.
            pending_storage_id_ = storage_id_;
            pending_object_handle_ = created_object_handle;
            Status transfer_failure = convert_status(wire);
            if (browser_.session && browser_.session->is_open &&
                !browser_.session->poisoned) {
                if (journal_) {
                    const Status review = journal_->mark_manual_review();
                    if (!review.ok()) {
                        pending_object_handle_ = 0;
                        pending_upload_intent_unresolved_ = true;
                        pending_cleanup_confirmation_required_ = true;
                        transfer_failure.message +=
                            "; remote object was not deleted because a durable manual-review marker could not be saved";
                        return transfer_failure;
                    }
                    pending_object_handle_ = 0;
                    pending_upload_intent_unresolved_ = true;
                    pending_cleanup_confirmation_required_ = true;
                }
                const MtpWireStatus cleanup =
                    mtp_wire_delete_object(browser_.session, created_object_handle);
                if (cleanup.ok()) {
                    if (journal_) {
                        const Status cleared = journal_->mark_cleared();
                        if (!cleared.ok()) {
                            pending_cleanup_confirmation_required_ = true;
                            pending_upload_restored_from_journal_ = true;
                            pending_upload_intent_unresolved_ = false;
                            transfer_failure.message +=
                                "; remote object was deleted but its journal marker could not be synced";
                            return transfer_failure;
                        }
                    }
                    pending_storage_id_ = 0;
                    pending_object_handle_ = 0;
                    pending_device_serial_.clear();
                    pending_cleanup_confirmation_required_ = false;
                    pending_cleanup_authorized_ = false;
                    pending_device_identity_verified_ = false;
                    pending_upload_intent_unresolved_ = false;
                    return transfer_failure;
                }
                transfer_failure.message +=
                    "; deleting the incomplete remote object failed, cleanup remains pending";
            } else {
                transfer_failure.message +=
                    "; the connection is unsynchronized, incomplete remote object cleanup is pending until reconnect";
            }
            return transfer_failure;
        }
        if (journal_) {
            const Status cleared = journal_->mark_cleared();
            if (!cleared.ok()) {
                pending_cleanup_confirmation_required_ = true;
                pending_upload_restored_from_journal_ = true;
                pending_cleanup_authorized_ = false;
                pending_device_identity_verified_ = false;
            } else {
                pending_storage_id_ = 0;
                pending_object_handle_ = 0;
                pending_device_serial_.clear();
                pending_cleanup_confirmation_required_ = false;
                pending_cleanup_authorized_ = false;
                pending_device_identity_verified_ = false;
                pending_upload_intent_unresolved_ = false;
            }
        } else {
            pending_storage_id_ = 0;
            pending_object_handle_ = 0;
            pending_device_serial_.clear();
            pending_cleanup_confirmation_required_ = false;
            pending_cleanup_authorized_ = false;
            pending_device_identity_verified_ = false;
            pending_upload_intent_unresolved_ = false;
        }
        std::fclose(spool_);
        spool_ = nullptr;
        begun_ = false;
        return Status::success();
    }

    void abort() noexcept override {
        if (spool_) std::fclose(spool_);
        spool_ = nullptr;
        begun_ = false;
        written_ = 0;
        expected_size_ = 0;
        parent_path_.clear();
        filename_.clear();
    }

private:
    bool cancel_requested() const noexcept {
        return cancel_check_ && cancel_check_(cancel_context_);
    }

    static int cancel_callback(void* opaque) noexcept {
        auto* self = static_cast<MtpWireUploadWriter*>(opaque);
        return self && self->cancel_requested() ? 1 : 0;
    }

    Status resolve_destination() {
        MtpWireStatus wire = mtp_wire_browser_open_storage(&browser_, storage_id_);
        if (!wire.ok()) return convert_status(wire);
        if (!storage_is_writable(browser_.storage_info.access_capability))
            return Status::failure(ErrorCode::PermissionDenied, "MTP storage is read-only");

        size_t start = 0;
        while (start < parent_path_.size()) {
            const size_t slash = parent_path_.find('/', start);
            const size_t end = slash == std::string::npos ? parent_path_.size() : slash;
            Status entered = find_and_enter(browser_, parent_path_.substr(start, end - start));
            if (!entered.ok()) return entered;
            start = end + 1;
        }
        parent_handle_ = browser_.depth
            ? browser_.directory_stack[browser_.depth - 1] : kMtpWireRootParent;

        MtpWireBrowserEntry entry[1]{};
        for (size_t offset = 0; offset < browser_.object_count; ++offset) {
            size_t count = 0;
            wire = mtp_wire_browser_get_page(&browser_, offset, entry, 1, &count);
            if (!wire.ok()) return convert_status(wire);
            if (count && !entry[0].metadata_valid)
                return Status::failure(ErrorCode::ProtocolError,
                    "Cannot verify destination-name conflicts because an existing MTP object's metadata is unavailable");
            if (count && filename_ == entry[0].filename)
                return Status::failure(ErrorCode::IoError,
                    "An object with this name already exists; overwrite is disabled");
        }
        return Status::success();
    }

    MtpWireBrowser& browser_;
    uint32_t storage_id_{0};
    PendingUploadJournal* journal_{nullptr};
    bool require_durable_journal_{false};
    std::FILE* spool_{nullptr};
    std::string parent_path_;
    std::string filename_;
    uint64_t expected_size_{0};
    uint64_t written_{0};
    uint32_t parent_handle_{0};
    bool begun_{false};
    CancelCheck cancel_check_{nullptr};
    void* cancel_context_{nullptr};
    TransferProgress progress_callback_{nullptr};
    void* progress_context_{nullptr};
    uint32_t& pending_storage_id_;
    uint32_t& pending_object_handle_;
    std::string& current_device_serial_;
    std::string& pending_device_serial_;
    bool& pending_cleanup_confirmation_required_;
    bool& pending_cleanup_authorized_;
    bool& pending_device_identity_verified_;
    bool& pending_upload_restored_from_journal_;
    bool& pending_upload_intent_unresolved_;
};
}

Status MtpWireFileSystemProvider::load_pending_upload_journal() {
    if (pending_journal_loaded_) return Status::success();
    if (!journal_) {
        pending_journal_loaded_ = true;
        return Status::success();
    }

    PendingUploadJournalEntry entry{};
    bool found = false;
    const Status loaded = journal_->load(entry, found);
    if (!loaded.ok()) return loaded;
    pending_journal_loaded_ = true;
    if (found && (entry.state == PendingUploadJournalState::Pending ||
                  entry.state == PendingUploadJournalState::Intent ||
                  entry.state == PendingUploadJournalState::ManualReview)) {
        pending_upload_storage_id_ = entry.storage_id;
        // Object handles are session-scoped and may be reused by the device.
        // Never expose a handle recovered from persistent storage to DeleteObject.
        pending_upload_object_handle_ = 0;
        pending_upload_device_serial_ = entry.device_serial;
        pending_upload_intent_unresolved_ = true;
        pending_upload_restored_from_journal_ = true;
        pending_cleanup_confirmation_required_ = true;
        pending_cleanup_authorized_ = false;
        pending_device_identity_verified_ = false;
    }
    return Status::success();
}

Status MtpWireFileSystemProvider::cleanup_pending_upload() {
    const Status loaded = load_pending_upload_journal();
    if (!loaded.ok()) return loaded;
    if (pending_upload_intent_unresolved_) {
        // The journal proves an upload was about to create an object, but no
        // durable handle exists. Never guess a handle or issue DeleteObject.
        pending_cleanup_confirmation_required_ = true;
        return Status::success();
    }
    if (pending_upload_object_handle_ == 0) {
        pending_cleanup_confirmation_required_ = false;
        pending_cleanup_authorized_ = false;
        pending_device_identity_verified_ = false;
        return Status::success();
    }
    if (!browser_.session || !browser_.session->is_open || browser_.session->poisoned) {
        return Status::failure(ErrorCode::NotConnected,
            "An incomplete MTP upload is awaiting cleanup; reconnect the device and retry");
    }

    if (pending_cleanup_confirmation_required_ && !pending_cleanup_authorized_)
        return Status::success();

    if (!pending_cleanup_authorized_ && !pending_device_identity_verified_) {
        std::string connected_serial;
        const Status identity = read_device_serial(browser_.session, connected_serial);
        if (identity.ok()) current_device_serial_ = connected_serial;
        else current_device_serial_.clear();
        if (browser_.session->poisoned)
            return Status::failure(ErrorCode::NotConnected,
                "MTP session became unsynchronized while checking device identity");

        const bool same_device = !pending_upload_device_serial_.empty() &&
            !current_device_serial_.empty() &&
            pending_upload_device_serial_ == current_device_serial_;
        if (!same_device) {
            // Never issue DeleteObject against a newly connected device unless
            // its serial matches or the user explicitly confirms device identity.
            pending_cleanup_confirmation_required_ = true;
            return Status::success();
        }
        pending_device_identity_verified_ = true;
    }
    const std::uint32_t cleanup_handle = pending_upload_object_handle_;
    if (journal_) {
        const Status review = journal_->mark_manual_review();
        if (!review.ok()) {
            pending_upload_object_handle_ = 0;
            pending_upload_intent_unresolved_ = true;
            pending_cleanup_confirmation_required_ = true;
            pending_cleanup_authorized_ = false;
            pending_device_identity_verified_ = false;
            return Status::failure(ErrorCode::IoError,
                "Cleanup was not attempted because its durable manual-review marker could not be saved");
        }
        // From this point onward, a restart must never retry this handle.
        pending_upload_object_handle_ = 0;
        pending_upload_intent_unresolved_ = true;
        pending_cleanup_confirmation_required_ = true;
        pending_cleanup_authorized_ = false;
    } else {
        pending_cleanup_confirmation_required_ = false;
    }
    const MtpWireStatus cleanup =
        mtp_wire_delete_object(browser_.session, cleanup_handle);
    if (!cleanup.ok()) {
        if (journal_) {
            return Status::failure(ErrorCode::ProtocolError,
                "DeleteObject failed after a durable manual-review marker; inspect the destination manually");
        }
        return Status::failure(ErrorCode::ProtocolError,
            "Unable to remove the incomplete MTP upload; cleanup remains pending");
    }
    if (journal_) {
        const Status cleared = journal_->mark_cleared();
        if (!cleared.ok()) {
            // The remote object is gone; keep the durable record for manual
            // review after restart rather than retrying DeleteObject in-process.
            pending_upload_storage_id_ = 0;
            pending_upload_object_handle_ = 0;
            pending_upload_device_serial_.clear();
            pending_cleanup_confirmation_required_ = false;
            pending_cleanup_authorized_ = false;
            pending_device_identity_verified_ = false;
            return cleared;
        }
    }
    pending_upload_storage_id_ = 0;
    pending_upload_object_handle_ = 0;
    pending_upload_device_serial_.clear();
    pending_cleanup_confirmation_required_ = false;
    pending_cleanup_authorized_ = false;
    pending_device_identity_verified_ = false;
    pending_upload_restored_from_journal_ = false;
    pending_upload_intent_unresolved_ = false;
    return Status::success();
}

Status MtpWireFileSystemProvider::retry_pending_upload_cleanup() {
    return cleanup_pending_upload();
}

Status MtpWireFileSystemProvider::acknowledge_pending_upload_intent_reviewed() {
    const Status loaded = load_pending_upload_journal();
    if (!loaded.ok()) return loaded;
    if (!pending_upload_intent_unresolved_ || pending_upload_object_handle_ != 0)
        return Status::failure(ErrorCode::InvalidArgument,
            "There is no unresolved recovered upload state to acknowledge");
    if (!journal_)
        return Status::failure(ErrorCode::PermissionDenied,
            "The recovered upload state cannot be acknowledged without its durable journal");
    const Status cleared = journal_->mark_cleared();
    if (!cleared.ok()) return cleared;
    pending_upload_storage_id_ = 0;
    pending_upload_object_handle_ = 0;
    pending_upload_device_serial_.clear();
    pending_cleanup_confirmation_required_ = false;
    pending_cleanup_authorized_ = false;
    pending_device_identity_verified_ = false;
    pending_upload_restored_from_journal_ = false;
    pending_upload_intent_unresolved_ = false;
    return Status::success();
}

Status MtpWireFileSystemProvider::enumerate_roots(std::vector<StorageRoot>& roots) {
    Status cleanup = cleanup_pending_upload();
    if (!cleanup.ok()) return cleanup;
    MtpWireStatus status = mtp_wire_browser_refresh_storages(&browser_);
    if (!status.ok()) return convert_status(status);
    std::vector<StorageRoot> next;
    next.reserve(browser_.storage_count);
    for (size_t i = 0; i < browser_.storage_count; ++i) {
        const uint32_t id = browser_.storage_ids[i];
        MtpWireStorageInfo info{};
        status = mtp_wire_get_storage_info(browser_.session, id, &browser_.dataset, &info);
        if (!status.ok()) return convert_status(status);
        const char* label = info.volume_identifier[0]
            ? info.volume_identifier : info.storage_description;
        next.push_back({std::to_string(id), safe_display_name(label, id),
                        StorageKind::Unknown, storage_is_writable(info.access_capability)});
    }
    roots = std::move(next);
    return Status::success();
}

Status MtpWireFileSystemProvider::list_directory(const std::string& root_id,
                                                  const std::string& relative_path,
                                                  std::vector<FileEntry>& entries) {
    Status cleanup = cleanup_pending_upload();
    if (!cleanup.ok()) return cleanup;
    uint32_t storage_id = 0;
    if (!parse_storage_id(root_id, storage_id))
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP storage identifier");
    if (!relative_path.empty()) {
        Status valid = validate_relative_path(relative_path);
        if (!valid.ok()) return valid;
    }

    MtpWireStatus status = mtp_wire_browser_open_storage(&browser_, storage_id);
    if (!status.ok()) return convert_status(status);

    size_t segment_start = 0;
    while (segment_start < relative_path.size()) {
        const size_t slash = relative_path.find('/', segment_start);
        const size_t end = slash == std::string::npos ? relative_path.size() : slash;
        const std::string segment = relative_path.substr(segment_start, end - segment_start);
        Status entered = find_and_enter(browser_, segment);
        if (!entered.ok()) return entered;
        segment_start = end + 1;
    }

    const bool writable = storage_is_writable(browser_.storage_info.access_capability);
    std::vector<FileEntry> next;
    next.reserve(browser_.object_count);
    MtpWireBrowserEntry page[kPageSize]{};
    for (size_t offset = 0; offset < browser_.object_count; offset += kPageSize) {
        size_t written = 0;
        status = mtp_wire_browser_get_page(&browser_, offset, page, kPageSize, &written);
        if (!status.ok()) return convert_status(status);
        for (size_t i = 0; i < written; ++i) {
            if (storage_id == pending_upload_storage_id_ &&
                page[i].handle == pending_upload_object_handle_)
                continue;
            FileEntry entry{};
            entry.name = page[i].filename;
            entry.path = relative_path.empty()
                ? entry.name : relative_path + "/" + entry.name;
            entry.object_id = std::to_string(page[i].handle);
            entry.kind = !page[i].metadata_valid ? EntryKind::Unknown :
                (page[i].is_directory ? EntryKind::Directory : EntryKind::File);
            entry.size_bytes = page[i].size_bytes;
            entry.size_known = page[i].metadata_valid && page[i].size_known;
            entry.readable = page[i].metadata_valid && !page[i].is_directory;
            entry.writable = page[i].metadata_valid && writable;
            next.push_back(std::move(entry));
        }
    }
    entries = std::move(next);
    return Status::success();
}

Status MtpWireFileSystemProvider::open_read(const std::string& root_id,
                                             const std::string& relative_path,
                                             std::unique_ptr<FileReader>& reader) {
    reader.reset();
    Status cleanup = cleanup_pending_upload();
    if (!cleanup.ok()) return cleanup;
    uint32_t storage_id = 0;
    if (!parse_storage_id(root_id, storage_id))
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP storage identifier");
    Status valid = validate_relative_path(relative_path);
    if (!valid.ok()) return valid;

    MtpWireStatus status = mtp_wire_browser_open_storage(&browser_, storage_id);
    if (!status.ok()) return convert_status(status);

    const size_t slash = relative_path.find_last_of('/');
    const std::string parent_path = slash == std::string::npos
        ? std::string{} : relative_path.substr(0, slash);
    const std::string filename = slash == std::string::npos
        ? relative_path : relative_path.substr(slash + 1);

    size_t segment_start = 0;
    while (segment_start < parent_path.size()) {
        const size_t next_slash = parent_path.find('/', segment_start);
        const size_t end = next_slash == std::string::npos
            ? parent_path.size() : next_slash;
        Status entered = find_and_enter(browser_,
            parent_path.substr(segment_start, end - segment_start));
        if (!entered.ok()) return entered;
        segment_start = end + 1;
    }

    MtpWireBrowserEntry entry[1]{};
    uint32_t object_handle = 0;
    bool found = false;
    for (size_t offset = 0; offset < browser_.object_count; ++offset) {
        size_t written = 0;
        status = mtp_wire_browser_get_page(&browser_, offset, entry, 1, &written);
        if (!status.ok()) return convert_status(status);
        if (written && filename == entry[0].filename) {
            if (storage_id == pending_upload_storage_id_ &&
                entry[0].handle == pending_upload_object_handle_)
                continue;
            if (entry[0].is_directory)
                return Status::failure(ErrorCode::InvalidArgument,
                                       "The requested MTP object is a directory");
            object_handle = entry[0].handle;
            found = true;
            break;
        }
    }
    if (!found)
        return Status::failure(ErrorCode::InvalidArgument, "MTP file does not exist");

    MtpWireObjectRead state{};
    status = mtp_wire_object_read_begin(browser_.session, object_handle, &state);
    if (!status.ok()) return convert_status(status);
    reader.reset(new MtpWireObjectReader(state));
    return Status::success();
}


Status MtpWireFileSystemProvider::create_directory(
    const std::string& root_id, const std::string& relative_path) {
    Status cleanup = cleanup_pending_upload();
    if (!cleanup.ok()) return cleanup;
    if (pending_upload_intent_unresolved_)
        return Status::failure(ErrorCode::PermissionDenied,
            "An unresolved pre-creation upload intent needs manual review; no object handle is available for safe cleanup");
    if (pending_upload_object_handle_ != 0 &&
        pending_cleanup_confirmation_required_)
        return Status::failure(ErrorCode::PermissionDenied,
            "A previous incomplete upload needs same-device confirmation before creating directories");

    uint32_t storage_id = 0;
    if (!parse_storage_id(root_id, storage_id))
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP storage identifier");
    const Status valid = validate_relative_path(relative_path);
    if (!valid.ok()) return valid;

    MtpWireStatus wire = mtp_wire_browser_open_storage(&browser_, storage_id);
    if (!wire.ok()) return convert_status(wire);
    if (!storage_is_writable(browser_.storage_info.access_capability))
        return Status::failure(ErrorCode::PermissionDenied, "MTP storage is read-only");

    const std::size_t separator = relative_path.find_last_of('/');
    const std::string parent_path = separator == std::string::npos
        ? std::string{} : relative_path.substr(0, separator);
    const std::string folder_name = separator == std::string::npos
        ? relative_path : relative_path.substr(separator + 1);
    if (folder_name.empty())
        return Status::failure(ErrorCode::InvalidArgument, "Directory name is empty");

    size_t start = 0;
    while (start < parent_path.size()) {
        const size_t slash = parent_path.find('/', start);
        const size_t end = slash == std::string::npos ? parent_path.size() : slash;
        Status entered = find_and_enter(browser_, parent_path.substr(start, end - start));
        if (!entered.ok()) return entered;
        start = end + 1;
    }

    MtpWireBrowserEntry entry[1]{};
    for (size_t offset = 0; offset < browser_.object_count; ++offset) {
        size_t count = 0;
        wire = mtp_wire_browser_get_page(&browser_, offset, entry, 1, &count);
        if (!wire.ok()) return convert_status(wire);
        if (!count) continue;
        if (!entry[0].metadata_valid)
            return Status::failure(ErrorCode::ProtocolError,
                "Cannot verify directory-name conflicts because an existing MTP object's metadata is unavailable");
        if (folder_name == entry[0].filename) {
            if (entry[0].is_directory) return Status::success();
            return Status::failure(ErrorCode::IoError,
                "Destination exists and is not a directory");
        }
    }

    MtpObjectInfoUpload info{};
    info.filename = folder_name;
    info.size_bytes = 0;
    info.storage_id = storage_id;
    info.parent_object = browser_.depth
        ? browser_.directory_stack[browser_.depth - 1] : kMtpWireRootParent;
    info.object_format = kMtpFormatAssociation;
    info.association_type = kMtpAssociationGenericFolder;

    std::vector<std::uint8_t> dataset;
    Status built = build_mtp_object_info_dataset(info, dataset);
    if (!built.ok()) return built;
    const uint32_t parameters[] = {storage_id, info.parent_object};
    MtpWireDataResponse response{};
    wire = mtp_wire_send_data(browser_.session, kMtpSendObjectInfo,
        parameters, 2, dataset.data(), dataset.size(), &response);
    if (!wire.ok()) return convert_status(wire);
    if (response.code != kMtpResponseOk || response.parameter_count != 3 ||
        response.parameters[0] != storage_id ||
        response.parameters[1] != info.parent_object ||
        response.parameters[2] == 0) {
        return Status::failure(ErrorCode::ProtocolError,
            "SendObjectInfo returned invalid storage, parent, or folder handle");
    }
    return Status::success();
}

Status MtpWireFileSystemProvider::create_atomic_writer(
    const std::string& root_id, std::unique_ptr<AtomicFileWriter>& writer) {
    writer.reset();
    Status cleanup = cleanup_pending_upload();
    if (!cleanup.ok()) return cleanup;
    uint32_t storage_id = 0;
    if (!parse_storage_id(root_id, storage_id))
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP storage identifier");
    if (pending_upload_intent_unresolved_)
        return Status::failure(ErrorCode::PermissionDenied,
            "An unresolved pre-creation upload intent needs manual review before another upload");
    if (pending_upload_object_handle_ != 0 &&
        pending_cleanup_confirmation_required_)
        return Status::failure(ErrorCode::PermissionDenied,
            "A previous incomplete upload needs same-device confirmation before another upload");
    if (require_durable_journal_ && (!journal_ || !journal_->available()))
        return Status::failure(ErrorCode::PermissionDenied,
            "Uploads are disabled because durable recovery storage is unavailable");
    writer.reset(new MtpWireUploadWriter(browser_, storage_id,
        pending_upload_storage_id_, pending_upload_object_handle_,
        current_device_serial_, pending_upload_device_serial_,
        pending_cleanup_confirmation_required_, pending_cleanup_authorized_,
        pending_device_identity_verified_, pending_upload_restored_from_journal_,
        pending_upload_intent_unresolved_, journal_, require_durable_journal_));
    return Status::success();
}

} // namespace mtp_explorer
