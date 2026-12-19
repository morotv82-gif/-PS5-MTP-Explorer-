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

    // A checksum mismatch must be rejected, and attempted appends must leave
    // the corrupt journal byte-for-byte intact for diagnosis/manual repair.
    {
        PendingUploadJournal journal(directory_fd);
        assert(journal.store_pending(0x11223344u, 91u, "SERIAL-X").ok());
    }
    int corrupt_fd = ::openat(directory_fd, ".ps5-mtp-upload-journal",
                              O_RDWR | O_NOFOLLOW);
    assert(corrupt_fd >= 0);
    struct stat corrupt_info{};
    assert(::fstat(corrupt_fd, &corrupt_info) == 0);
    assert(corrupt_info.st_size == 28 + 8 + 4);
    unsigned char checksum_byte = 0;
    assert(::pread(corrupt_fd, &checksum_byte, 1, corrupt_info.st_size - 1) == 1);
    checksum_byte ^= 0xffu;
    assert(::pwrite(corrupt_fd, &checksum_byte, 1, corrupt_info.st_size - 1) == 1);
    assert(::fsync(corrupt_fd) == 0);
    assert(::close(corrupt_fd) == 0);

    std::string corrupt_snapshot(static_cast<std::size_t>(corrupt_info.st_size), '\0');
    corrupt_fd = ::openat(directory_fd, ".ps5-mtp-upload-journal", O_RDONLY | O_NOFOLLOW);
    assert(corrupt_fd >= 0);
    assert(::read(corrupt_fd, &corrupt_snapshot[0], corrupt_snapshot.size()) ==
           static_cast<ssize_t>(corrupt_snapshot.size()));
    assert(::close(corrupt_fd) == 0);
    {
        PendingUploadJournal journal(directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = false;
        const Status failed_load = journal.load(entry, found);
        assert(!failed_load.ok());
        assert(failed_load.code == ErrorCode::ProtocolError);
        const Status failed_append = journal.store_pending(
            0x11223344u, 92u, "SERIAL-Y");
        assert(!failed_append.ok());
        assert(failed_append.code == ErrorCode::ProtocolError);
    }
    corrupt_fd = ::openat(directory_fd, ".ps5-mtp-upload-journal", O_RDONLY | O_NOFOLLOW);
    assert(corrupt_fd >= 0);
    std::string after_failed_append(corrupt_snapshot.size(), '\0');
    assert(::read(corrupt_fd, &after_failed_append[0], after_failed_append.size()) ==
           static_cast<ssize_t>(after_failed_append.size()));
    assert(::close(corrupt_fd) == 0);
    assert(after_failed_append == corrupt_snapshot);
    (void)::unlinkat(directory_fd, ".ps5-mtp-upload-journal", 0);

    // Invalid record magic is rejected before any record can be trusted.
    const unsigned char invalid_record[32]{};
    corrupt_fd = ::openat(directory_fd, ".ps5-mtp-upload-journal",
        O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    assert(corrupt_fd >= 0);
    assert(::write(corrupt_fd, invalid_record, sizeof(invalid_record)) ==
           static_cast<ssize_t>(sizeof(invalid_record)));
    assert(::fsync(corrupt_fd) == 0);
    assert(::close(corrupt_fd) == 0);
    {
        PendingUploadJournal journal(directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = false;
        const Status failed_load = journal.load(entry, found);
        assert(!failed_load.ok());
        assert(failed_load.code == ErrorCode::ProtocolError);
        const Status failed_append = journal.store_pending(
            0x11223344u, 93u, "SERIAL-Z");
        assert(!failed_append.ok());
        assert(failed_append.code == ErrorCode::ProtocolError);
    }
    struct stat invalid_info{};
    assert(::fstatat(directory_fd, ".ps5-mtp-upload-journal",
                     &invalid_info, AT_SYMLINK_NOFOLLOW) == 0);
    assert(invalid_info.st_size == static_cast<off_t>(sizeof(invalid_record)));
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

    // A FIFO at the journal path is not a regular journal. Opening it must
    // not block waiting for a peer; recovery and append must fail closed.
    assert(::mkfifoat(directory_fd, ".ps5-mtp-upload-journal", 0600) == 0);
    {
        PendingUploadJournal fifo_journal(directory_fd);
        assert(fifo_journal.available());
        PendingUploadJournalEntry entry{};
        bool found = false;
        const Status load_fifo = fifo_journal.load(entry, found);
        assert(!load_fifo.ok());
        assert(load_fifo.code == ErrorCode::ProtocolError);
        const Status append_fifo = fifo_journal.store_pending(
            0x11223344u, 89u, "SERIAL-C");
        assert(!append_fifo.ok());
        assert(append_fifo.code == ErrorCode::ProtocolError);
    }
    struct stat fifo_info{};
    assert(::fstatat(directory_fd, ".ps5-mtp-upload-journal",
                     &fifo_info, AT_SYMLINK_NOFOLLOW) == 0);
    assert(S_ISFIFO(fifo_info.st_mode));
    assert(::unlinkat(directory_fd, ".ps5-mtp-upload-journal", 0) == 0);

    // A regular file descriptor is not an acceptable trusted directory root.
    const int not_directory_fd = ::openat(directory_fd, "not-a-directory",
        O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(not_directory_fd >= 0);
    {
        PendingUploadJournal unavailable_journal(not_directory_fd);
        assert(!unavailable_journal.available());
        PendingUploadJournalEntry entry{};
        bool found = false;
        const Status unavailable_load = unavailable_journal.load(entry, found);
        assert(!unavailable_load.ok());
        assert(unavailable_load.code == ErrorCode::IoError);
    }
    assert(::close(not_directory_fd) == 0);
    assert(::unlinkat(directory_fd, "not-a-directory", 0) == 0);

    (void)::close(directory_fd);
    (void)::rmdir(directory);
    return 0;
}
