#include "mtp_explorer/pending_upload_journal.hpp"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace mtp_explorer {
namespace {
constexpr std::uint32_t kMagic = 0x4a50544du; // "MTPJ" in little endian.
constexpr std::uint16_t kVersion = 1;
constexpr std::size_t kHeaderSize = 28;
constexpr std::size_t kIntentHeaderSize = 40;
constexpr std::size_t kChecksumSize = 4;
constexpr std::size_t kMaxSerialSize = 256;
constexpr std::size_t kMaxFilenameSize = 1024;
constexpr std::size_t kMaxJournalSize = 1024 * 1024;
// The PS5 explorer owns one process-wide journal namespace. Serialize reads and
// appends across journal instances so sequence allocation and record publication
// are one critical section, including startup/recovery reads.
std::recursive_mutex& journal_mutex() {
    static std::recursive_mutex mutex;
    return mutex;
}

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

bool safe_relative_upload_name(const std::string& name) {
    if (name.empty() || name.size() > kMaxFilenameSize || name.front() == '/' ||
        name.find('\0') != std::string::npos)
        return false;
    std::size_t start = 0;
    while (start < name.size()) {
        const std::size_t slash = name.find('/', start);
        const std::size_t end = slash == std::string::npos ? name.size() : slash;
        const std::size_t length = end - start;
        if (length == 0 || (length == 1 && name[start] == '.') ||
            (length == 2 && name[start] == '.' && name[start + 1] == '.'))
            return false;
        for (std::size_t i = start; i < end; ++i) {
            const unsigned char ch = static_cast<unsigned char>(name[i]);
            if (ch < 0x20 || ch == 0x7f || ch == '\\')
                return false;
        }
        if (slash == std::string::npos) break;
        start = slash + 1;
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
    std::lock_guard<std::recursive_mutex> lock(journal_mutex());
    entry = {};
    found = false;
    if (!available())
        return Status::failure(ErrorCode::IoError, "Upload recovery journal directory is unavailable");

    const int fd = ::openat(directory_fd_, file_name_.c_str(), O_RDONLY | O_NOFOLLOW);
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
        const std::uint16_t extra_size = get16(record + 26);
        const auto state = static_cast<PendingUploadJournalState>(raw_state);
        const bool intent = version == 2 && state == PendingUploadJournalState::Intent;
        const std::size_t header_size = intent ? kIntentHeaderSize : kHeaderSize;
        const std::size_t variable_size = static_cast<std::size_t>(serial_size) +
            (intent ? static_cast<std::size_t>(extra_size) : 0u);
        const std::size_t record_size = header_size + variable_size + kChecksumSize;
        if (magic != kMagic || (version != kVersion && version != 2) ||
            (!intent && (version != kVersion || extra_size != 0 ||
                (raw_state != static_cast<std::uint16_t>(PendingUploadJournalState::Pending) &&
                 raw_state != static_cast<std::uint16_t>(PendingUploadJournalState::Cleared) &&
                 raw_state != static_cast<std::uint16_t>(PendingUploadJournalState::ManualReview)))) ||
            (intent && (serial_size > kMaxSerialSize || extra_size == 0 ||
                extra_size > kMaxFilenameSize || object_handle != 0 || storage_id == 0)) ||
            serial_size > kMaxSerialSize || record_size > bytes.size() - offset ||
            sequence == 0 || sequence <= previous_sequence) {
            return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal record header is invalid");
        }
        const std::uint32_t stored_checksum = get32(record + header_size + variable_size);
        if (stored_checksum != checksum(record, header_size + variable_size))
            return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal checksum mismatch");
        // Device identities are consumed by recovery matching. Reject embedded
        // NUL bytes when reading persisted data just as we do on append.
        if (serial_size != 0 &&
            std::memchr(record + header_size, '\\0', serial_size) != nullptr)
            return Status::failure(ErrorCode::ProtocolError,
                "Upload recovery journal device identity contains a NUL byte");

        if (state == PendingUploadJournalState::Pending &&
            (storage_id == 0 || object_handle == 0))
            return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal has an invalid pending object");
        if ((state == PendingUploadJournalState::Cleared ||
             state == PendingUploadJournalState::ManualReview) &&
            (storage_id != 0 || object_handle != 0 || serial_size != 0))
            return Status::failure(ErrorCode::ProtocolError,
                "Upload recovery journal terminal marker is invalid");

        entry = {};
        entry.state = state;
        entry.sequence = sequence;
        entry.storage_id = storage_id;
        entry.object_handle = object_handle;
        entry.device_serial.assign(
            reinterpret_cast<const char*>(record + header_size), serial_size);
        if (intent) {
            entry.parent_handle = get32(record + 28);
            entry.expected_size = get64(record + 32);
            entry.filename.assign(reinterpret_cast<const char*>(
                record + header_size + serial_size), extra_size);
            if (!safe_relative_upload_name(entry.filename) ||
                entry.expected_size > static_cast<std::uint64_t>(
                    std::numeric_limits<std::uint32_t>::max()) - 12u)
                return Status::failure(ErrorCode::ProtocolError,
                    "Upload intent filename or expected size is invalid");
        }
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
    std::lock_guard<std::recursive_mutex> lock(journal_mutex());
    if (!available())
        return Status::failure(ErrorCode::IoError, "Upload recovery journal directory is unavailable");
    if (device_serial.size() > kMaxSerialSize ||
        device_serial.find('\0') != std::string::npos)
        return Status::failure(ErrorCode::InvalidArgument,
            "Device serial exceeds journal limits or contains a NUL byte");

    PendingUploadJournalEntry previous{};
    bool found = false;
    Status loaded = load(previous, found);
    if (!loaded.ok()) return loaded;
    if (found && previous.sequence == std::numeric_limits<std::uint64_t>::max())
        return Status::failure(ErrorCode::IoError, "Upload recovery journal sequence is exhausted");

    const std::uint64_t sequence = found ? previous.sequence + 1 : 1;
    const std::size_t record_size = kHeaderSize + device_serial.size() + kChecksumSize;
    std::vector<std::uint8_t> record(record_size, 0);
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

    bool created = false;
    int fd = ::openat(directory_fd_, file_name_.c_str(),
        O_WRONLY | O_APPEND | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd >= 0) {
        created = true;
    } else if (errno == EEXIST) {
        fd = ::openat(directory_fd_, file_name_.c_str(),
            O_WRONLY | O_APPEND | O_NOFOLLOW);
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

Status PendingUploadJournal::append_intent(std::uint32_t storage_id,
                                           std::uint32_t parent_handle,
                                           std::uint64_t expected_size,
                                           const std::string& filename,
                                           const std::string& device_serial) {
    std::lock_guard<std::recursive_mutex> lock(journal_mutex());
    if (!available())
        return Status::failure(ErrorCode::IoError, "Upload recovery journal directory is unavailable");
    if (storage_id == 0 || !safe_relative_upload_name(filename) ||
        expected_size > static_cast<std::uint64_t>(
            std::numeric_limits<std::uint32_t>::max()) - 12u ||
        device_serial.size() > kMaxSerialSize ||
        device_serial.find('\0') != std::string::npos)
        return Status::failure(ErrorCode::InvalidArgument,
            "Upload intent filename, size, or device identity is invalid");

    PendingUploadJournalEntry previous{};
    bool found = false;
    Status loaded = load(previous, found);
    if (!loaded.ok()) return loaded;
    if (found && previous.sequence == std::numeric_limits<std::uint64_t>::max())
        return Status::failure(ErrorCode::IoError, "Upload recovery journal sequence is exhausted");
    const std::uint64_t sequence = found ? previous.sequence + 1 : 1;
    const std::size_t variable_size = device_serial.size() + filename.size();
    std::vector<std::uint8_t> record(kIntentHeaderSize + variable_size + kChecksumSize, 0);
    put32(record.data(), kMagic);
    put16(record.data() + 4, 2);
    put16(record.data() + 6, static_cast<std::uint16_t>(PendingUploadJournalState::Intent));
    put64(record.data() + 8, sequence);
    put32(record.data() + 16, storage_id);
    put32(record.data() + 20, 0);
    put16(record.data() + 24, static_cast<std::uint16_t>(device_serial.size()));
    put16(record.data() + 26, static_cast<std::uint16_t>(filename.size()));
    put32(record.data() + 28, parent_handle);
    put64(record.data() + 32, expected_size);
    if (!device_serial.empty())
        std::memcpy(record.data() + kIntentHeaderSize, device_serial.data(), device_serial.size());
    std::memcpy(record.data() + kIntentHeaderSize + device_serial.size(),
                filename.data(), filename.size());
    put32(record.data() + kIntentHeaderSize + variable_size,
          checksum(record.data(), kIntentHeaderSize + variable_size));

    bool created = false;
    int fd = ::openat(directory_fd_, file_name_.c_str(),
        O_WRONLY | O_APPEND | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd >= 0) created = true;
    else if (errno == EEXIST)
        fd = ::openat(directory_fd_, file_name_.c_str(), O_WRONLY | O_APPEND | O_NOFOLLOW);
    if (fd < 0)
        return Status::failure(ErrorCode::IoError, "Opening upload recovery journal for intent append failed");
    struct stat info{};
    if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0 ||
        static_cast<std::uint64_t>(info.st_size) > kMaxJournalSize - record.size()) {
        (void)::close(fd);
        return Status::failure(ErrorCode::ProtocolError, "Upload recovery journal changed or is full");
    }
    Status written = write_all(fd, record.data(), record.size());
    if (written.ok() && ::fsync(fd) != 0)
        written = Status::failure(ErrorCode::IoError, "Syncing upload intent journal failed");
    if (::close(fd) != 0 && written.ok())
        written = Status::failure(ErrorCode::IoError, "Closing upload intent journal failed");
    if (written.ok() && created && ::fsync(directory_fd_) != 0)
        written = Status::failure(ErrorCode::IoError, "Syncing upload intent directory failed");
    return written;
}

Status PendingUploadJournal::store_intent(std::uint32_t storage_id,
                                          std::uint32_t parent_handle,
                                          std::uint64_t expected_size,
                                          const std::string& filename,
                                          const std::string& device_serial) {
    return append_intent(storage_id, parent_handle, expected_size, filename, device_serial);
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
    return append_record(PendingUploadJournalState::Cleared, 0, 0, {});
}

Status PendingUploadJournal::mark_manual_review() {
    return append_record(PendingUploadJournalState::ManualReview, 0, 0, {});
}

} // namespace mtp_explorer
