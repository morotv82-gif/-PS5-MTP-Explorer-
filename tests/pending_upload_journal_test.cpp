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

namespace {
void put16le(std::uint8_t* p, std::uint16_t value) {
    p[0] = static_cast<std::uint8_t>(value);
    p[1] = static_cast<std::uint8_t>(value >> 8);
}
void put32le(std::uint8_t* p, std::uint32_t value) {
    put16le(p, static_cast<std::uint16_t>(value));
    put16le(p + 2, static_cast<std::uint16_t>(value >> 16));
}
void put64le(std::uint8_t* p, std::uint64_t value) {
    put32le(p, static_cast<std::uint32_t>(value));
    put32le(p + 4, static_cast<std::uint32_t>(value >> 32));
}
std::uint32_t journal_checksum(const std::uint8_t* bytes, std::size_t size) {
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 16777619u;
    }
    return hash;
}
} // namespace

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

    // A checksum-valid v2 intent with an embedded NUL in its device serial
    // must be rejected by the parser, not accepted as a persisted identity.
    char nul_directory_template[] = "/tmp/mtp-journal-nul-test-XXXXXX";
    char* nul_directory = ::mkdtemp(nul_directory_template);
    assert(nul_directory != nullptr);
    const int nul_directory_fd = ::open(nul_directory, O_RDONLY | O_DIRECTORY);
    assert(nul_directory_fd >= 0);
    std::vector<std::uint8_t> malformed_intent(40 + 1 + 8 + 4, 0);
    put32le(malformed_intent.data(), 0x4a50544du);
    put16le(malformed_intent.data() + 4, 2);
    put16le(malformed_intent.data() + 6,
            static_cast<std::uint16_t>(PendingUploadJournalState::Intent));
    put64le(malformed_intent.data() + 8, 1);
    put32le(malformed_intent.data() + 16, 1);
    put16le(malformed_intent.data() + 24, 1);
    put16le(malformed_intent.data() + 26, 8);
    malformed_intent[40] = 0; // Invalid NUL byte in device serial.
    std::memcpy(malformed_intent.data() + 41, "file.bin", 8);
    put32le(malformed_intent.data() + 49,
            journal_checksum(malformed_intent.data(), 49));
    const int malformed_fd = ::openat(nul_directory_fd,
        ".ps5-mtp-upload-journal", O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(malformed_fd >= 0);
    assert(::write(malformed_fd, malformed_intent.data(),
                   malformed_intent.size()) ==
           static_cast<ssize_t>(malformed_intent.size()));
    assert(::fsync(malformed_fd) == 0);
    assert(::close(malformed_fd) == 0);
    {
        PendingUploadJournal recovered(nul_directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = false;
        const Status status = recovered.load(entry, found);
        assert(!status.ok());
        assert(status.code == ErrorCode::ProtocolError);
        assert(!found);
    }
    (void)::unlinkat(nul_directory_fd, ".ps5-mtp-upload-journal", 0);

    // A checksum mismatch must fail closed even when the record length and
    // header are otherwise valid.
    malformed_intent[49] ^= 0x01;
    const int checksum_fd = ::openat(nul_directory_fd,
        ".ps5-mtp-upload-journal", O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(checksum_fd >= 0);
    assert(::write(checksum_fd, malformed_intent.data(),
                   malformed_intent.size()) ==
           static_cast<ssize_t>(malformed_intent.size()));
    assert(::close(checksum_fd) == 0);
    {
        PendingUploadJournal recovered(nul_directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = false;
        const Status status = recovered.load(entry, found);
        assert(!status.ok());
        assert(status.code == ErrorCode::ProtocolError);
        assert(!found);
    }
    (void)::unlinkat(nul_directory_fd, ".ps5-mtp-upload-journal", 0);
    (void)::close(nul_directory_fd);
    (void)::rmdir(nul_directory);

    // A symlink at the journal path is an open failure, never an empty journal
    // and never a writable alias to the symlink target.
    char symlink_directory_template[] = "/tmp/mtp-journal-link-test-XXXXXX";
    char* symlink_directory = ::mkdtemp(symlink_directory_template);
    assert(symlink_directory != nullptr);
    const int symlink_directory_fd =
        ::open(symlink_directory, O_RDONLY | O_DIRECTORY);
    assert(symlink_directory_fd >= 0);
    const int target_fd = ::openat(symlink_directory_fd, "target",
        O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(target_fd >= 0);
    const char target_data[] = "do-not-touch";
    assert(::write(target_fd, target_data, sizeof(target_data) - 1) ==
           static_cast<ssize_t>(sizeof(target_data) - 1));
    assert(::close(target_fd) == 0);
    assert(::symlinkat("target", symlink_directory_fd,
                       ".ps5-mtp-upload-journal") == 0);
    {
        PendingUploadJournal recovered(symlink_directory_fd);
        PendingUploadJournalEntry entry{};
        bool found = true;
        const Status status = recovered.load(entry, found);
        assert(!status.ok());
        assert(status.code == ErrorCode::IoError);
        assert(!found);
        assert(recovered.store_pending(1, 2, "SERIAL").code ==
               ErrorCode::IoError);
    }
    const int verify_target_fd = ::openat(symlink_directory_fd, "target", O_RDONLY);
    assert(verify_target_fd >= 0);
    char verify_target[sizeof(target_data)]{};
    assert(::read(verify_target_fd, verify_target, sizeof(target_data) - 1) ==
           static_cast<ssize_t>(sizeof(target_data) - 1));
    assert(std::memcmp(verify_target, target_data, sizeof(target_data) - 1) == 0);
    assert(::close(verify_target_fd) == 0);
    (void)::unlinkat(symlink_directory_fd, ".ps5-mtp-upload-journal", 0);
    (void)::unlinkat(symlink_directory_fd, "target", 0);
    (void)::close(symlink_directory_fd);
    (void)::rmdir(symlink_directory);
    return 0;
}
