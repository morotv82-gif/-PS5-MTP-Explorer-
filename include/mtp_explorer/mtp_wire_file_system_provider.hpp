#pragma once

#include "mtp_explorer/filesystem_provider.hpp"
#include "mtp_explorer/mtp_wire_browser.hpp"
#include "mtp_explorer/pending_upload_journal.hpp"

namespace mtp_explorer {

class MtpWireFileSystemProvider final : public FileSystemProvider {
public:
    explicit MtpWireFileSystemProvider(
        MtpWireBrowser& browser, PendingUploadJournal* journal = nullptr,
        bool require_durable_journal = false) noexcept
        : browser_(browser), journal_(journal),
          require_durable_journal_(require_durable_journal) {}

    bool upload_recovery_available() const noexcept {
        return journal_ && journal_->available();
    }

    Status enumerate_roots(std::vector<StorageRoot>& roots) override;
    Status list_directory(const std::string& root_id,
                          const std::string& relative_path,
                          std::vector<FileEntry>& entries) override;
    Status open_read(const std::string& root_id,
                     const std::string& relative_path,
                     std::unique_ptr<FileReader>& reader) override;
    Status create_atomic_writer(const std::string& root_id,
                                std::unique_ptr<AtomicFileWriter>& writer) override;
    Status create_directory(const std::string& root_id,
                            const std::string& relative_path) override;

    bool has_pending_upload_cleanup() const noexcept {
        return pending_upload_object_handle_ != 0 || pending_upload_intent_unresolved_;
    }
    bool pending_upload_intent_unresolved() const noexcept {
        return pending_upload_intent_unresolved_;
    }
    bool pending_cleanup_confirmation_required() const noexcept {
        return pending_cleanup_confirmation_required_;
    }
    const std::string& pending_upload_device_serial() const noexcept {
        return pending_upload_device_serial_;
    }
    const std::string& current_device_serial() const noexcept {
        return current_device_serial_;
    }
    void authorize_pending_upload_cleanup() noexcept {
        pending_cleanup_authorized_ = true;
    }
    void reset_device_identity_cache() noexcept {
        current_device_serial_.clear();
        // A transport reconnect may reset/reuse MTP object handles. Any
        // outstanding live handle becomes unsafe and requires manual review.
        if (pending_upload_object_handle_ != 0) {
            pending_upload_object_handle_ = 0;
            pending_upload_intent_unresolved_ = true;
            pending_upload_restored_from_journal_ = true;
            pending_cleanup_confirmation_required_ = true;
        } else if (!pending_upload_restored_from_journal_) {
            pending_cleanup_confirmation_required_ = false;
        }
        pending_cleanup_authorized_ = false;
        pending_device_identity_verified_ = false;
    }
    Status retry_pending_upload_cleanup();
    // Call only after the user manually inspected the recorded destination and
    // removed any orphaned partial object. This clears metadata; it never deletes.
    Status acknowledge_pending_upload_intent_reviewed();

private:
    Status load_pending_upload_journal();
    Status cleanup_pending_upload();

    MtpWireBrowser& browser_;
    PendingUploadJournal* journal_{nullptr};
    bool require_durable_journal_{false};
    bool pending_journal_loaded_{false};
    bool pending_upload_restored_from_journal_{false};
    bool pending_upload_intent_unresolved_{false};
    uint32_t pending_upload_storage_id_{0};
    uint32_t pending_upload_object_handle_{0};
    std::string current_device_serial_;
    std::string pending_upload_device_serial_;
    bool pending_cleanup_confirmation_required_{false};
    bool pending_cleanup_authorized_{false};
    bool pending_device_identity_verified_{false};
};

} // namespace mtp_explorer
