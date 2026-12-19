#include "mtp_explorer/pending_upload_journal.hpp"

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace mtp_explorer {
namespace {
constexpr std::uint32_t kMagic = 0x4a50544du; // "MTPJ" in little endian.
constexpr std::uint16_t kVersion = 1;
constexpr std::size_t kHeaderSize = 28;
constexpr std::size_t kChecksumSize = 4;
constexpr std::size_t kMaxSerialSize = 256;
constexpr std::size_t kMaxJournalSize = 1024 * 1024;

void put16(std::uint8_t* p, std::uint16_t v) {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
}
void put32(std::uint8_t* p, std::uint32_t v) {
    put16(p, static_cast<std::uint16_t>(v));
    put16(p + 2, static_cast<std::uint16_t>(v >> 16));
}
void put64(std::uint8_t* p, std::uint64_t v) {
    put32(p, static_cast<std::uint32_t>(v));
    put32(p + 4, static_cast<std::uint32_t>(v >> 32));
}
std::uint16_t get16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0]) |
           static_cast<std::uint16_t>(p[1] << 8);
}
std::uint32_t get32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(get16(p)) |
           (static_cast<std::uint32_t>(get16(p + 2)) << 16);
}
std::uint64_t get64(const std::uint8_t* p) {
    return static_cast<std::uint64_t>(get32(p)) |
           (static_cast<std::uint64_t>(get32(p + 4)) << 32);
}
std::uint32_t checksum(const std::uint8_t* bytes, std::size_t size) {
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 16777619u;
    }
    return hash;
}
bool safe_file_name(const std::string& name) {
    if (name.empty() || name.size() > 128 || name == "." || name == "..")
        return false;
    for (unsigned char ch : name) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_'))
            return false;
    }
    return true;
}
Status write_all(int fd, const std::uint8_t* bytes, std::size_t size) {
    std::size_t offset = 0;
    while (offset < size) {
        const ssize_t written = ::write(fd, bytes + offset, size - offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0)
            return Status::failure(ErrorCode::IoError, "Writing upload recovery journal failed");
        offset += static_cast<std::size_t>(written);
    }
    return Status::success();
}
std::vector<std::uint8_t> encode_record(
    PendingUploadJournalState state, std::uint64_t sequence,
    std::uint32_t storage_id, std::uint32_t object_handle,
    const std::string& device_serial) {
    const std::size_t size = kHeaderSize + device_serial.size() + kChecksumSize;
    std::vector<std::uint8_t> record(size, 0);
    put32(record.data(), kMagic);
    put16(record.data() + 4, kVersion);
    put16(record.data() + 6, static_cast<std::uint16_t>(state));
    put64(record.data() + 8, sequence);
    put32(record.data() + 16, storage_id);
    put32(record.data() + 20, object_handle);
    put16(record.data() + 24, static_cast<std::uint16_t>(device_serial.size()));
    if (!device_serial.empty())
        std::memcpy(record.data() + kHeaderSize, device_serial.data(), device_serial.size());
    put32(record.data() + kHeaderSize + device_serial.size(),
          checksum(record.data(), kHeaderSize + device_serial.size()));
    return record;
}

Status replace_with_snapshot(int directory_fd, const std::string& file_name,
                              const PendingUploadJournalEntry& entry) {
    static std::atomic<std::uint64_t> temporary_sequence{1};
    const auto record = encode_record(entry.state, entry.sequence,
        entry.storage_id, entry.object_handle, entry.device_serial);
    std::string temporary_name;
    int fd = -1;
    for (unsigned int attempt = 0; attempt < 64; ++attempt) {
        temporary_name = file_name + ".tmp-" +
            std::to_string(::getpid()) + "-" +
            std::to_string(temporary_sequence.fetch_add(1, std::memory_order_relaxed));
        fd = ::openat(directory_fd, temporary_name.c_str(),
            O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (fd >= 0) break;
        if (errno != EEXIST)
            return Status::failure(ErrorCode::IoError, "Creating compacted upload recovery journal failed");
    }
    if (fd < 0)
        return Status::failure(ErrorCode::IoError, "No unique temporary journal name is available");

    Status written = write_all(fd, record.data(), record.size());
    if (written.ok() && ::fsync(fd) != 0)
        written = Status::failure(ErrorCode::IoError, "Syncing compacted upload recovery journal failed");
    if (::close(fd) != 0 && written.ok())
        written = Status::failure(ErrorCode::IoError, "Closing compacted upload recovery journal failed");
    if (!written.ok()) {
        (void)::unlinkat(directory_fd, temporary_name.c_str(), 0);
        return written;
    }
    if (::renameat(directory_fd, temporary_name.c_str(),
                   directory_fd, file_name.c_str()) != 0) {
        (void)::unlinkat(directory_fd, temporary_name.c_str(), 0);
        return Status::failure(ErrorCode::IoError, "Publishing compacted upload recovery journal failed");
    }
    if (::fsync(directory_fd) != 0)
        return Status::failure(ErrorCode::IoError, "Syncing compacted upload recovery journal directory failed");
    return Status::success();
}
} // namespace

PendingUploadJournal::PendingUploadJournal(int trusted_directory_fd,
                                           std::string file_name)
    : file_name_(std::move(file_name)) {
    if (trusted_directory_fd < 0 || !safe_file_name(file_name_)) return;
    directory_fd_ = ::dup(trusted_directory_fd);
    if (directory_fd_ < 0) return;
    struct stat info{};
    if (::fstat(directory_fd_, &info) != 0 || !S_ISDIR(info.st_mode)) {
        (void)::close(directory_fd_);
        directory_fd_ = -1;
    }
}

PendingUploadJournal::~PendingUploadJournal() {
    if (directory_fd_ >= 0) (void)::close(directory_fd_);
}

Status PendingUploadJournal::load(PendingUploadJournalEntry& entry,
                                  bool& found) const {
    entry = {};
    found = false;
    if (!available())
        return Status::failure(ErrorCode::IoError, "Upload recovery journal directory is unavailable");

    const int fd = ::openat(directory_fd_, file_name_.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        if (errno == ENOENT) return Status::success();
        return Status::failure(ErrorCode::IoError, "Opening upload recovery journal failed");
    }

    struct stat info{};
    if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) ||
        info.st_size < 0 || static_cast<std::uint64_t>(info.st_size) > kMaxJournalSize) {
        (void)::close(fd);
        return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal is not a bounded regular file");
    }

    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(info.st_size));
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const ssize_t count = ::read(fd, bytes.data() + offset, bytes.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            (void)::close(fd);
            return Status::failure(ErrorCode::IoError, "Reading upload recovery journal failed");
        }
        offset += static_cast<std::size_t>(count);
    }
    (void)::close(fd);

    offset = 0;
    std::uint64_t previous_sequence = 0;
    while (offset < bytes.size()) {
        if (bytes.size() - offset < kHeaderSize + kChecksumSize)
            return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal has a truncated record");
        const std::uint8_t* record = bytes.data() + offset;
        const std::uint32_t magic = get32(record);
        const std::uint16_t version = get16(record + 4);
        const std::uint16_t raw_state = get16(record + 6);
        const std::uint64_t sequence = get64(record + 8);
        const std::uint32_t storage_id = get32(record + 16);
        const std::uint32_t object_handle = get32(record + 20);
        const std::uint16_t serial_size = get16(record + 24);
        const std::uint16_t reserved = get16(record + 26);
        const std::size_t record_size = kHeaderSize + serial_size + kChecksumSize;
        if (magic != kMagic || version != kVersion || reserved != 0 ||
            serial_size > kMaxSerialSize || record_size > bytes.size() - offset ||
            sequence == 0 || sequence <= previous_sequence ||
            (raw_state != static_cast<std::uint16_t>(PendingUploadJournalState::Pending) &&
             raw_state != static_cast<std::uint16_t>(PendingUploadJournalState::Cleared))) {
            return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal record header is invalid");
        }
        const std::uint32_t stored_checksum = get32(record + kHeaderSize + serial_size);
        if (stored_checksum != checksum(record, kHeaderSize + serial_size))
            return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal checksum mismatch");

        const auto state = static_cast<PendingUploadJournalState>(raw_state);
        if (state == PendingUploadJournalState::Pending &&
            (storage_id == 0 || object_handle == 0))
            return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal has an invalid pending object");
        if (state == PendingUploadJournalState::Cleared &&
            (storage_id != 0 || object_handle != 0 || serial_size != 0))
            return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal clear marker is invalid");

        entry.state = state;
        entry.sequence = sequence;
        entry.storage_id = storage_id;
        entry.object_handle = object_handle;
        entry.device_serial.assign(
            reinterpret_cast<const char*>(record + kHeaderSize), serial_size);
        found = true;
        previous_sequence = sequence;
        offset += record_size;
    }
    return Status::success();
}

Status PendingUploadJournal::append_record(PendingUploadJournalState state,
                                           std::uint32_t storage_id,
                                           std::uint32_t object_handle,
                                           const std::string& device_serial) {
    if (!available())
        return Status::failure(ErrorCode::IoError, "Upload recovery journal directory is unavailable");
    if (device_serial.size() > kMaxSerialSize)
        return Status::failure(ErrorCode::InvalidArgument, "Device serial exceeds journal limit");

    PendingUploadJournalEntry previous{};
    bool found = false;
    Status loaded = load(previous, found);
    if (!loaded.ok()) return loaded;
    if (state == PendingUploadJournalState::Pending && found &&
        previous.state == PendingUploadJournalState::Pending) {
        return Status::failure(ErrorCode::InvalidArgument,
            "An unresolved upload recovery record must be cleared before another upload");
    }
    if (found && previous.sequence == std::numeric_limits<std::uint64_t>::max())
        return Status::failure(ErrorCode::IoError, "Upload recovery journal sequence is exhausted");

    const std::uint64_t sequence = found ? previous.sequence + 1 : 1;
    const std::size_t record_size = kHeaderSize + device_serial.size() + kChecksumSize;
    const std::vector<std::uint8_t> record =
        encode_record(state, sequence, storage_id, object_handle, device_serial);

    bool created = false;
    int fd = ::openat(directory_fd_, file_name_.c_str(),
        O_WRONLY | O_APPEND | O_CREAT | O_EXCL | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd >= 0) {
        created = true;
    } else if (errno == EEXIST) {
        fd = ::openat(directory_fd_, file_name_.c_str(),
            O_WRONLY | O_APPEND | O_NOFOLLOW | O_NONBLOCK);
    }
    if (fd < 0)
        return Status::failure(ErrorCode::IoError, "Opening upload recovery journal for append failed");

    struct stat info{};
    if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0 ||
        static_cast<std::uint64_t>(info.st_size) > kMaxJournalSize - record_size) {
        (void)::close(fd);
        return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal changed or is full");
    }

    Status written = write_all(fd, record.data(), record.size());
    if (written.ok() && ::fsync(fd) != 0)
        written = Status::failure(ErrorCode::IoError, "Syncing upload recovery journal failed");
    if (::close(fd) != 0 && written.ok())
        written = Status::failure(ErrorCode::IoError, "Closing upload recovery journal failed");
    if (written.ok() && created && ::fsync(directory_fd_) != 0)
        written = Status::failure(ErrorCode::IoError, "Syncing upload recovery journal directory failed");
    return written;
}

Status PendingUploadJournal::store_pending(std::uint32_t storage_id,
                                           std::uint32_t object_handle,
                                           const std::string& device_serial) {
    if (storage_id == 0 || object_handle == 0)
        return Status::failure(ErrorCode::InvalidArgument, "Pending upload identifiers must be nonzero");
    return append_record(PendingUploadJournalState::Pending, storage_id,
                         object_handle, device_serial);
}

Status PendingUploadJournal::mark_cleared() {
    Status appended = append_record(PendingUploadJournalState::Cleared, 0, 0, {});
    if (!appended.ok()) return appended;

    // The durable clear marker is written first. Only then replace the history
    // with a single checksummed snapshot; a crash during compaction leaves the
    // already-durable append-only history intact.
    PendingUploadJournalEntry latest{};
    bool found = false;
    Status loaded = load(latest, found);
    if (!loaded.ok()) return loaded;
    if (!found || latest.state != PendingUploadJournalState::Cleared)
        return Status::failure(ErrorCode::ProtocolError,
                               "Upload recovery journal clear snapshot is unavailable");
    return replace_with_snapshot(directory_fd_, file_name_, latest);
}

} // namespace mtp_explorer
