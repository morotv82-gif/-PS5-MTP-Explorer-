#include "mtp_explorer/pending_upload_journal.hpp"

#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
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
        const Status duplicate_pending =
            journal.store_pending(0x11223344u, 78u, "SERIAL-A");
        assert(!duplicate_pending.ok());
        assert(duplicate_pending.code == ErrorCode::InvalidArgument);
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

        // A stale temporary file from an interrupted prior compaction must
        // never be truncated or reused if the process ID is recycled.
        const std::string stale_temp = ".ps5-mtp-upload-journal.tmp-" +
            std::to_string(::getpid()) + "-1";
        const int stale_fd = ::openat(directory_fd, stale_temp.c_str(),
            O_WRONLY | O_CREAT | O_EXCL, 0600);
        assert(stale_fd >= 0);
        const char stale_marker[] = "keep-stale-temp";
        assert(::write(stale_fd, stale_marker, sizeof(stale_marker) - 1) ==
               static_cast<ssize_t>(sizeof(stale_marker) - 1));
        assert(::close(stale_fd) == 0);

        assert(recovered.mark_cleared().ok());

        const int stale_verify_fd = ::openat(directory_fd, stale_temp.c_str(), O_RDONLY);
        assert(stale_verify_fd >= 0);
        char stale_verify[32]{};
        assert(::read(stale_verify_fd, stale_verify, sizeof(stale_verify)) ==
               static_cast<ssize_t>(sizeof(stale_marker) - 1));
        assert(::close(stale_verify_fd) == 0);
        assert(std::string(stale_verify) == "keep-stale-temp");
        assert(::unlinkat(directory_fd, stale_temp.c_str(), 0) == 0);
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

        struct stat journal_info{};
        assert(::fstatat(directory_fd, ".ps5-mtp-upload-journal",
                         &journal_info, AT_SYMLINK_NOFOLLOW) == 0);
        assert(journal_info.st_size == 32); // One compacted clear snapshot.
    }

    // Repeated completed uploads must not grow the durable journal without bound.
    {
        PendingUploadJournal journal(directory_fd);
        for (std::uint32_t i = 0; i < 100; ++i) {
            assert(journal.store_pending(0x11223344u, 100u + i, "SERIAL-A").ok());
            assert(journal.mark_cleared().ok());
        }
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(journal.load(entry, found).ok());
        assert(found);
        assert(entry.state == PendingUploadJournalState::Cleared);
        assert(entry.sequence == 202);
        struct stat journal_info{};
        assert(::fstatat(directory_fd, ".ps5-mtp-upload-journal",
                         &journal_info, AT_SYMLINK_NOFOLLOW) == 0);
        assert(journal_info.st_size == 32);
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

    // A journal path replaced by a symlink must fail closed. In particular,
    // an unsuccessful journal open must never truncate or append to its target.
    const int target_fd = ::openat(directory_fd, "journal-target.bin",
                                   O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(target_fd >= 0);
    const char target_data[] = "preserve-this-target";
    assert(::write(target_fd, target_data, sizeof(target_data) - 1) ==
           static_cast<ssize_t>(sizeof(target_data) - 1));
    assert(::fsync(target_fd) == 0);
    assert(::close(target_fd) == 0);
    assert(::symlinkat("journal-target.bin", directory_fd,
                       ".ps5-mtp-upload-journal") == 0);
    {
        PendingUploadJournal symlinked_journal(directory_fd);
        assert(symlinked_journal.available());
        const Status failed = symlinked_journal.store_pending(
            0x11223344u, 88u, "SERIAL-B");
        assert(!failed.ok());
    }
    const int verify_fd = ::openat(directory_fd, "journal-target.bin", O_RDONLY);
    assert(verify_fd >= 0);
    char verify_data[64]{};
    assert(::read(verify_fd, verify_data, sizeof(verify_data)) ==
           static_cast<ssize_t>(sizeof(target_data) - 1));
    assert(::close(verify_fd) == 0);
    assert(std::string(verify_data) == "preserve-this-target");

    (void)::unlinkat(directory_fd, ".ps5-mtp-upload-journal", 0);
    (void)::unlinkat(directory_fd, "journal-target.bin", 0);
    (void)::close(directory_fd);
    (void)::rmdir(directory);
    return 0;
}
