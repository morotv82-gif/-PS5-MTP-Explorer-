#include "mtp_explorer/pending_upload_journal.hpp"

#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <thread>
#include <vector>
#include <stdlib.h>
#include <unistd.h>

using namespace mtp_explorer;

int main() {
    char directory_template[] = "/tmp/mtp-journal-test-XXXXXX";
    char* directory = ::mkdtemp(directory_template);
    assert(directory != nullptr);
    const int directory_fd = ::open(directory, O_RDONLY | O_DIRECTORY);
    assert(directory_fd >= 0);

    {
        PendingUploadJournal journal(directory_fd);
        assert(journal.available());
        PendingUploadJournalEntry entry{};
        bool found = true;
        assert(journal.load(entry, found).ok());
        assert(!found);

        assert(journal.store_pending(0x11223344u, 77u, "SERIAL-A").ok());
    }

    // A newly constructed journal instance simulates provider/process recreation.
    {
        PendingUploadJournal recovered(directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(recovered.load(entry, found).ok());
        assert(found);
        assert(entry.state == PendingUploadJournalState::Pending);
        assert(entry.sequence == 1);
        assert(entry.storage_id == 0x11223344u);
        assert(entry.object_handle == 77u);
        assert(entry.device_serial == "SERIAL-A");

        assert(recovered.mark_cleared().ok());
    }

    {
        PendingUploadJournal recovered(directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(recovered.load(entry, found).ok());
        assert(found);
        assert(entry.state == PendingUploadJournalState::Cleared);
        assert(entry.sequence == 2);
        assert(entry.storage_id == 0);
        assert(entry.object_handle == 0);
        assert(entry.device_serial.empty());
    }

    // Version 2 intent records coexist with the original version 1
    // pending/cleared records and survive journal object recreation.
    {
        PendingUploadJournal journal(directory_fd);
        assert(journal.store_intent(0x11223344u, 0xffffffffu, 4096,
                                    "nested/photo.bin", "SERIAL-A").ok());
    }
    {
        PendingUploadJournal recovered(directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(recovered.load(entry, found).ok());
        assert(found);
        assert(entry.state == PendingUploadJournalState::Intent);
        assert(entry.sequence == 3);
        assert(entry.storage_id == 0x11223344u);
        assert(entry.object_handle == 0);
        assert(entry.parent_handle == 0xffffffffu);
        assert(entry.expected_size == 4096);
        assert(entry.filename == "nested/photo.bin");
        assert(entry.device_serial == "SERIAL-A");
        assert(recovered.store_pending(0x11223344u, 88u, "SERIAL-A").ok());
        assert(recovered.load(entry, found).ok());
        assert(entry.state == PendingUploadJournalState::Pending);
        assert(entry.sequence == 4);
        assert(entry.object_handle == 88u);
        assert(recovered.mark_manual_review().ok());
        assert(recovered.load(entry, found).ok());
        assert(entry.state == PendingUploadJournalState::ManualReview);
        assert(entry.storage_id == 0);
        assert(entry.object_handle == 0);
        assert(recovered.mark_cleared().ok());
        assert(recovered.store_intent(0x11223344u, 0xffffffffu, 64,
                                      "after-review.bin", "SERIAL-A").ok());
        assert(recovered.load(entry, found).ok());
        assert(entry.state == PendingUploadJournalState::Intent);
        assert(entry.sequence == 7);
    }

    // Intent records must reject traversal, absolute paths, empty path
    // components, embedded NULs, and sizes outside one MTP container.
    {
        PendingUploadJournal validation(directory_fd);
        assert(validation.store_intent(0x11223344u, 0xffffffffu, 1,
                                       "../escape.bin", "SERIAL-A").code ==
               ErrorCode::InvalidArgument);
        assert(validation.store_intent(0x11223344u, 0xffffffffu, 1,
                                       "/absolute.bin", "SERIAL-A").code ==
               ErrorCode::InvalidArgument);
        assert(validation.store_intent(0x11223344u, 0xffffffffu, 1,
                                       "folder//file.bin", "SERIAL-A").code ==
               ErrorCode::InvalidArgument);
        const std::string nul_name("bad\0name.bin", 12);
        assert(validation.store_intent(0x11223344u, 0xffffffffu, 1,
                                       nul_name, "SERIAL-A").code ==
               ErrorCode::InvalidArgument);
        const std::string nul_serial("SERIAL\0A", 8);
        assert(validation.store_intent(0x11223344u, 0xffffffffu, 1,
                                       "valid.bin", nul_serial).code ==
               ErrorCode::InvalidArgument);
        assert(validation.store_pending(0x11223344u, 99u,
                                       nul_serial).code ==
               ErrorCode::InvalidArgument);
        assert(validation.store_intent(0x11223344u, 0xffffffffu,
                                       0xffffffffu, "oversized.bin",
                                       "SERIAL-A").code ==
               ErrorCode::InvalidArgument);
    }

    // Concurrent journal instances in this process must allocate unique,
    // strictly increasing sequence numbers without corrupting the append log.
    {
        constexpr int kWriters = 4;
        constexpr int kRecordsPerWriter = 6;
        std::vector<std::thread> writers;
        for (int writer = 0; writer < kWriters; ++writer) {
            writers.emplace_back([directory_fd, writer]() {
                PendingUploadJournal concurrent(directory_fd);
                assert(concurrent.available());
                for (int record = 0; record < kRecordsPerWriter; ++record) {
                    const std::uint32_t handle = static_cast<std::uint32_t>(
                        1000 + writer * kRecordsPerWriter + record);
                    assert(concurrent.store_pending(0x11223344u, handle,
                                                    "SERIAL-CONCURRENT").ok());
                }
            });
        }
        for (auto& writer : writers) writer.join();
        PendingUploadJournal recovered(directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(recovered.load(entry, found).ok());
        assert(found);
        assert(entry.state == PendingUploadJournalState::Pending);
        assert(entry.sequence == 31);
        assert(entry.device_serial == "SERIAL-CONCURRENT");
    }

    // A torn/corrupt tail must fail closed; it must never be interpreted as a
    // valid pending object or silently erase the last durable state.
    const int journal_fd = ::openat(directory_fd, ".ps5-mtp-upload-journal",
                                    O_WRONLY | O_APPEND | O_NOFOLLOW);
    assert(journal_fd >= 0);
    const char torn = 'x';
    assert(::write(journal_fd, &torn, 1) == 1);
    assert(::fsync(journal_fd) == 0);
    assert(::close(journal_fd) == 0);

    {
        PendingUploadJournal recovered(directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = false;
        const Status status = recovered.load(entry, found);
        assert(!status.ok());
        assert(status.code == ErrorCode::ProtocolError);
    }

    (void)::unlinkat(directory_fd, ".ps5-mtp-upload-journal", 0);
    (void)::close(directory_fd);
    (void)::rmdir(directory);
    return 0;
}
