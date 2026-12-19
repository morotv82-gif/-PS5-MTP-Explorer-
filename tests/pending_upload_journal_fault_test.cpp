#include "mtp_explorer/pending_upload_journal.hpp"

#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace mtp_explorer;

namespace {
int fsync_calls = 0;
int fail_fsync_call = 0;
bool interrupt_next_write = false;
bool short_then_fail_write = false;
bool fail_next_rename = false;
bool fail_next_close = false;
}

extern "C" int __real_fsync(int);
extern "C" ssize_t __real_write(int, const void*, size_t);
extern "C" int __real_renameat(int, const char*, int, const char*);
extern "C" int __real_close(int);

extern "C" int __wrap_fsync(int fd) {
    ++fsync_calls;
    if (fail_fsync_call != 0 && fsync_calls == fail_fsync_call) {
        errno = EIO;
        return -1;
    }
    return __real_fsync(fd);
}

extern "C" ssize_t __wrap_write(int fd, const void* data, size_t size) {
    if (interrupt_next_write) {
        interrupt_next_write = false;
        errno = EINTR;
        return -1;
    }
    if (short_then_fail_write) {
        short_then_fail_write = false;
        const size_t partial = size > 1 ? size / 2 : 1;
        const ssize_t written = __real_write(fd, data, partial);
        if (written < 0) return written;
        errno = ENOSPC;
        return -1;
    }
    return __real_write(fd, data, size);
}

extern "C" int __wrap_renameat(int old_dir, const char* old_name,
                                int new_dir, const char* new_name) {
    if (fail_next_rename) {
        fail_next_rename = false;
        errno = EIO;
        return -1;
    }
    return __real_renameat(old_dir, old_name, new_dir, new_name);
}

extern "C" int __wrap_close(int fd) {
    const bool fail = fail_next_close;
    fail_next_close = false;
    const int result = __real_close(fd);
    if (fail && result == 0) {
        errno = EIO;
        return -1;
    }
    return result;
}

static std::string read_file_at(int dirfd, const char* name) {
    const int fd = ::openat(dirfd, name, O_RDONLY | O_NOFOLLOW);
    assert(fd >= 0);
    std::string bytes;
    char buffer[256];
    for (;;) {
        const ssize_t count = ::read(fd, buffer, sizeof(buffer));
        if (count == 0) break;
        assert(count > 0);
        bytes.append(buffer, static_cast<std::size_t>(count));
    }
    assert(::close(fd) == 0);
    return bytes;
}

int main() {
    char directory_template[] = "/tmp/mtp-journal-fault-test-XXXXXX";
    char* directory = ::mkdtemp(directory_template);
    assert(directory != nullptr);
    const int dirfd = ::open(directory, O_RDONLY | O_DIRECTORY);
    assert(dirfd >= 0);

    // EINTR must be retried without losing or duplicating record bytes.
    {
        PendingUploadJournal journal(dirfd);
        interrupt_next_write = true;
        assert(journal.store_pending(11, 21, "EINTR").ok());
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(journal.load(entry, found).ok() && found);
        assert(entry.state == PendingUploadJournalState::Pending);
        assert(entry.storage_id == 11 && entry.object_handle == 21);
        assert(::unlinkat(dirfd, ".ps5-mtp-upload-journal", 0) == 0);
    }

    // A short write followed by ENOSPC leaves a torn record. It must fail
    // closed and a later append must not overwrite or extend that evidence.
    {
        PendingUploadJournal journal(dirfd);
        short_then_fail_write = true;
        const Status failed = journal.store_pending(12, 22, "PARTIAL");
        assert(!failed.ok() && failed.code == ErrorCode::IoError);
        const std::string before = read_file_at(dirfd, ".ps5-mtp-upload-journal");
        assert(!before.empty());
        PendingUploadJournalEntry entry{};
        bool found = false;
        const Status load = journal.load(entry, found);
        assert(!load.ok() && load.code == ErrorCode::ProtocolError);
        const Status append = journal.store_pending(13, 23, "MUST-NOT-APPEND");
        assert(!append.ok() && append.code == ErrorCode::ProtocolError);
        assert(read_file_at(dirfd, ".ps5-mtp-upload-journal") == before);
        assert(::unlinkat(dirfd, ".ps5-mtp-upload-journal", 0) == 0);
    }

    // If fsync reports failure after a complete append, the API reports an
    // error. The visible record is still parsed conservatively and blocks a
    // second pending upload; this test does not claim power-loss durability.
    {
        PendingUploadJournal journal(dirfd);
        fsync_calls = 0;
        fail_fsync_call = 1;
        const Status failed = journal.store_pending(14, 24, "FSYNC");
        fail_fsync_call = 0;
        assert(!failed.ok() && failed.code == ErrorCode::IoError);
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(journal.load(entry, found).ok() && found);
        assert(entry.state == PendingUploadJournalState::Pending);
        const Status duplicate = journal.store_pending(14, 25, "FSYNC");
        assert(!duplicate.ok());
        assert(duplicate.code == ErrorCode::InvalidArgument);
        assert(::unlinkat(dirfd, ".ps5-mtp-upload-journal", 0) == 0);
    }

    // Failure to sync the directory after first creating the journal is
    // reported. The visible record can still be loaded in this process, but
    // the test deliberately makes no claim about persistence after power loss.
    {
        PendingUploadJournal journal(dirfd);
        fsync_calls = 0;
        fail_fsync_call = 2; // journal file, then containing directory.
        const Status failed = journal.store_pending(141, 241, "CREATE-DIRSYNC");
        fail_fsync_call = 0;
        assert(!failed.ok() && failed.code == ErrorCode::IoError);
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(journal.load(entry, found).ok() && found);
        assert(entry.state == PendingUploadJournalState::Pending);
        assert(::unlinkat(dirfd, ".ps5-mtp-upload-journal", 0) == 0);
    }

    // A failed close is surfaced even though the descriptor was closed. The
    // next load determines the actual visible state rather than assuming loss.
    {
        PendingUploadJournal journal(dirfd);
        fail_next_close = true;
        const Status failed = journal.store_pending(15, 25, "CLOSE");
        assert(!failed.ok() && failed.code == ErrorCode::IoError);
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(journal.load(entry, found).ok() && found);
        assert(entry.state == PendingUploadJournalState::Pending);
        assert(::unlinkat(dirfd, ".ps5-mtp-upload-journal", 0) == 0);
    }

    // Rename failure during compaction must leave the append-only history
    // intact. Its durable clear marker remains the authoritative latest state.
    {
        PendingUploadJournal journal(dirfd);
        assert(journal.store_pending(16, 26, "RENAME").ok());
        fail_next_rename = true;
        const Status failed = journal.mark_cleared();
        assert(!failed.ok() && failed.code == ErrorCode::IoError);
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(journal.load(entry, found).ok() && found);
        assert(entry.state == PendingUploadJournalState::Cleared);
        assert(entry.sequence == 2);
        assert(::unlinkat(dirfd, ".ps5-mtp-upload-journal", 0) == 0);
    }

    // If syncing the replacement temporary file fails, it must not be
    // published over the original journal. The append-only clear marker is
    // already durable, so recovery still sees Cleared in the original history.
    {
        PendingUploadJournal journal(dirfd);
        assert(journal.store_pending(171, 271, "TEMP-FSYNC").ok());
        fsync_calls = 0;
        fail_fsync_call = 2; // clear append succeeds; temp snapshot sync fails.
        const Status failed = journal.mark_cleared();
        fail_fsync_call = 0;
        assert(!failed.ok() && failed.code == ErrorCode::IoError);
        struct stat info{};
        assert(::fstatat(dirfd, ".ps5-mtp-upload-journal", &info,
                         AT_SYMLINK_NOFOLLOW) == 0);
        assert(info.st_size > 32); // Original append-only history was not replaced.
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(journal.load(entry, found).ok() && found);
        assert(entry.state == PendingUploadJournalState::Cleared);
        assert(entry.sequence == 2);
        assert(::unlinkat(dirfd, ".ps5-mtp-upload-journal", 0) == 0);
    }

    // Directory fsync failure occurs after rename has become visible. The
    // caller receives an error because post-crash name durability is unknown;
    // current-process recovery must nevertheless parse the clear snapshot.
    {
        PendingUploadJournal journal(dirfd);
        assert(journal.store_pending(17, 27, "DIRSYNC").ok());
        fsync_calls = 0;
        fail_fsync_call = 3; // append record, temp file, then directory.
        const Status failed = journal.mark_cleared();
        fail_fsync_call = 0;
        assert(!failed.ok() && failed.code == ErrorCode::IoError);
        PendingUploadJournalEntry entry{};
        bool found = false;
        assert(journal.load(entry, found).ok() && found);
        assert(entry.state == PendingUploadJournalState::Cleared);
        assert(entry.sequence == 2);
        assert(::unlinkat(dirfd, ".ps5-mtp-upload-journal", 0) == 0);
    }

    assert(::close(dirfd) == 0);
    assert(::rmdir(directory) == 0);
    return 0;
}
