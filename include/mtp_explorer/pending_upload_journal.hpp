#pragma once

#include "mtp_explorer/result.hpp"

#include <cstdint>
#include <string>

namespace mtp_explorer {

enum class PendingUploadJournalState : std::uint16_t {
    Empty = 0,
    Pending = 1,
    Cleared = 2,
    Intent = 3,
    ManualReview = 4
};

struct PendingUploadJournalEntry {
    PendingUploadJournalState state{PendingUploadJournalState::Empty};
    std::uint64_t sequence{0};
    std::uint32_t storage_id{0};
    std::uint32_t object_handle{0};
    std::string device_serial;
    std::uint32_t parent_handle{0};
    std::uint64_t expected_size{0};
    std::string filename;
};

// Append-only journal rooted at an already-open, trusted directory descriptor.
// It deliberately never removes or rewrites records: a torn tail is detected
// and treated as an error rather than risking stale cleanup against a new object.
class PendingUploadJournal {
public:
    explicit PendingUploadJournal(int trusted_directory_fd,
                                  std::string file_name = ".ps5-mtp-upload-journal");
    ~PendingUploadJournal();

    PendingUploadJournal(const PendingUploadJournal&) = delete;
    PendingUploadJournal& operator=(const PendingUploadJournal&) = delete;

    bool available() const noexcept { return directory_fd_ >= 0; }
    Status load(PendingUploadJournalEntry& entry, bool& found) const;
    Status store_intent(std::uint32_t storage_id, std::uint32_t parent_handle,
                        std::uint64_t expected_size, const std::string& filename,
                        const std::string& device_serial);
    Status store_pending(std::uint32_t storage_id, std::uint32_t object_handle,
                         const std::string& device_serial);
    Status mark_cleared();
    Status mark_manual_review();

private:
    Status append_intent(std::uint32_t storage_id, std::uint32_t parent_handle,
                         std::uint64_t expected_size, const std::string& filename,
                         const std::string& device_serial);
    Status append_record(PendingUploadJournalState state,
                         std::uint32_t storage_id,
                         std::uint32_t object_handle,
                         const std::string& device_serial);

    int directory_fd_{-1};
    std::string file_name_;
};

} // namespace mtp_explorer
