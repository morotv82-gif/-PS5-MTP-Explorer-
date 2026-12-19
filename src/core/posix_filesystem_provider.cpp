#include "mtp_explorer/posix_filesystem_provider.hpp"

#include "mtp_explorer/posix_rooted_fs.hpp"
#include "mtp_explorer/safe_path.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>

namespace mtp_explorer {
namespace {

constexpr std::size_t kMaximumDirectoryEntries = 4096;
std::atomic<std::uint64_t> g_temporary_file_counter{1};

Status errno_status(const char* operation) {
    if (errno == EACCES || errno == EPERM || errno == EROFS) {
        return Status::failure(ErrorCode::PermissionDenied, operation);
    }
    if (errno == ENOENT || errno == ENOTDIR || errno == ELOOP ||
        errno == EEXIST || errno == EISDIR || errno == ENAMETOOLONG) {
        return Status::failure(ErrorCode::InvalidArgument, operation);
    }
    return Status::failure(ErrorCode::IoError, operation);
}

bool valid_root_id(const std::string& id) {
    if (id.empty() || id.size() > 128) return false;
    for (const unsigned char ch : id) {
        if (!((ch >= 'a' && ch <= 'z') ||
              (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')) {
            return false;
        }
    }
    return true;
}

class PosixFileReader final : public FileReader {
public:
    explicit PosixFileReader(int fd) : fd_(fd) {}
    ~PosixFileReader() override {
        if (fd_ >= 0) ::close(fd_);
    }

    Status read(std::uint8_t* buffer, std::size_t capacity,
                std::size_t& bytes_read) override {
        bytes_read = 0;
        if (fd_ < 0 || (buffer == nullptr && capacity != 0)) {
            return Status::failure(ErrorCode::InvalidArgument,
                                   "Invalid POSIX file reader state");
        }
        if (capacity == 0) return Status::success();

        ssize_t count = -1;
        do {
            count = ::read(fd_, buffer, capacity);
        } while (count < 0 && errno == EINTR);

        if (count < 0) return errno_status("Unable to read source file");
        bytes_read = static_cast<std::size_t>(count);
        return Status::success();
    }

private:
    int fd_{-1};
};

class PosixAtomicFileWriter final : public AtomicFileWriter {
public:
    explicit PosixAtomicFileWriter(int root_fd) {
        root_fd_ = ::dup(root_fd);
    }

    ~PosixAtomicFileWriter() override {
        abort();
        if (root_fd_ >= 0) ::close(root_fd_);
    }

    bool valid() const noexcept { return root_fd_ >= 0; }

    Status begin(const std::string& relative_path,
                 std::uint64_t expected_size,
                 bool replace_existing) override {
        if (root_fd_ < 0 || begun_ || committed_ || relative_path.empty()) {
            return Status::failure(ErrorCode::InvalidArgument,
                                   "Invalid atomic writer state or path");
        }
        const Status path_status = validate_relative_path(relative_path);
        if (!path_status.ok()) return path_status;
        if (expected_size >
            static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
            return Status::failure(ErrorCode::ResourceLimit,
                                   "Destination file size exceeds POSIX file limits");
        }

        const auto separator = relative_path.find_last_of('/');
        const std::string parent_path = separator == std::string::npos
            ? std::string{} : relative_path.substr(0, separator);
        final_name_ = separator == std::string::npos
            ? relative_path : relative_path.substr(separator + 1);

        if (parent_path.empty()) {
            parent_fd_ = ::dup(root_fd_);
        } else {
            const Status parent_status = open_file_beneath(
                root_fd_, parent_path, O_RDONLY | O_DIRECTORY, 0, parent_fd_);
            if (!parent_status.ok()) return parent_status;
        }
        if (parent_fd_ < 0) {
            return errno_status("Unable to open destination parent directory");
        }

        struct stat existing {};
        if (::fstatat(parent_fd_, final_name_.c_str(), &existing,
                      AT_SYMLINK_NOFOLLOW) == 0) {
            if (!S_ISREG(existing.st_mode)) {
                cleanup();
                return Status::failure(ErrorCode::InvalidArgument,
                                       "Destination exists and is not a regular file");
            }
            if (!replace_existing) {
                cleanup();
                return Status::failure(ErrorCode::InvalidArgument,
                                       "Destination file already exists");
            }
            target_existed_ = true;
            target_device_ = existing.st_dev;
            target_inode_ = existing.st_ino;
        } else if (errno == ENOENT) {
            target_existed_ = false;
        } else {
            const Status status = errno_status("Unable to inspect destination file");
            cleanup();
            return status;
        }

        replace_existing_ = replace_existing;
        expected_size_ = expected_size;

        for (unsigned int attempt = 0; attempt < 128; ++attempt) {
            const auto counter = g_temporary_file_counter.fetch_add(
                1, std::memory_order_relaxed);
            temporary_name_ = ".mtp-explorer-tmp-" + std::to_string(::getpid()) +
                              "-" + std::to_string(counter);
            file_fd_ = ::openat(parent_fd_, temporary_name_.c_str(),
                                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW,
                                static_cast<mode_t>(0600));
            if (file_fd_ >= 0) {
                begun_ = true;
                return Status::success();
            }
            if (errno != EEXIST) {
                const Status status = errno_status("Unable to create private temporary file");
                cleanup();
                return status;
            }
        }

        cleanup();
        return Status::failure(ErrorCode::ResourceLimit,
                               "Unable to allocate a unique temporary filename");
    }

    Status write(const std::uint8_t* data, std::size_t size,
                 std::size_t& bytes_written) override {
        bytes_written = 0;
        if (!begun_ || committed_ || file_fd_ < 0 ||
            (data == nullptr && size != 0)) {
            return Status::failure(ErrorCode::InvalidArgument,
                                   "Atomic destination is not writable");
        }
        if (size == 0) return Status::success();

        const std::size_t request = std::min(
            size, static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
        ssize_t count = -1;
        do {
            count = ::write(file_fd_, data, request);
        } while (count < 0 && errno == EINTR);

        if (count < 0) return errno_status("Unable to write temporary destination file");
        if (count == 0) {
            return Status::failure(ErrorCode::IoError,
                                   "Temporary destination returned a zero-byte write");
        }
        bytes_written = static_cast<std::size_t>(count);
        return Status::success();
    }

    Status commit() override {
        if (!begun_ || committed_ || file_fd_ < 0 || parent_fd_ < 0) {
            return Status::failure(ErrorCode::InvalidArgument,
                                   "Atomic destination is not ready to commit");
        }

        struct stat temporary {};
        if (::fstat(file_fd_, &temporary) != 0) {
            return errno_status("Unable to inspect temporary destination file");
        }
        struct stat temporary_path {};
        if (temporary_name_.empty() ||
            ::fstatat(parent_fd_, temporary_name_.c_str(), &temporary_path,
                      AT_SYMLINK_NOFOLLOW) != 0 ||
            !S_ISREG(temporary_path.st_mode) ||
            temporary_path.st_dev != temporary.st_dev ||
            temporary_path.st_ino != temporary.st_ino) {
            return Status::failure(
                ErrorCode::InvalidArgument,
                "Temporary destination path changed before publication");
        }
        if (!S_ISREG(temporary.st_mode) ||
            temporary.st_size < 0 ||
            static_cast<std::uint64_t>(temporary.st_size) != expected_size_) {
            return Status::failure(ErrorCode::IoError,
                                   "Temporary destination size does not match expected size");
        }
        if (::fsync(file_fd_) != 0) {
            return errno_status("Unable to flush temporary destination file");
        }

        struct stat current {};
        const int current_result = ::fstatat(
            parent_fd_, final_name_.c_str(), &current, AT_SYMLINK_NOFOLLOW);
        const bool current_exists = current_result == 0;
        if (!current_exists && errno != ENOENT) {
            return errno_status("Unable to re-check destination before commit");
        }

        if (target_existed_) {
            if (!replace_existing_ || !current_exists ||
                !S_ISREG(current.st_mode) ||
                current.st_dev != target_device_ ||
                current.st_ino != target_inode_) {
                return Status::failure(
                    ErrorCode::InvalidArgument,
                    "Destination changed after replacement was approved");
            }
            if (::renameat(parent_fd_, temporary_name_.c_str(),
                           parent_fd_, final_name_.c_str()) != 0) {
                return errno_status("Unable to atomically replace destination file");
            }
            temporary_name_.clear();
        } else {
            if (current_exists) {
                return Status::failure(
                    ErrorCode::InvalidArgument,
                    "Destination appeared while the transfer was in progress");
            }
            // linkat is used for exclusive publication: unlike renameat, it
            // fails atomically with EEXIST instead of overwriting a new file.
            if (::linkat(parent_fd_, temporary_name_.c_str(),
                         parent_fd_, final_name_.c_str(), 0) != 0) {
                return errno_status("Unable to publish new destination without overwrite");
            }
            if (::unlinkat(parent_fd_, temporary_name_.c_str(), 0) == 0) {
                temporary_name_.clear();
            }
        }

        committed_ = true;
        begun_ = false;
        if (file_fd_ >= 0) {
            ::close(file_fd_);
            file_fd_ = -1;
        }
        if (temporary_name_.empty() && parent_fd_ >= 0) {
            ::close(parent_fd_);
            parent_fd_ = -1;
        }
        return Status::success();
    }

    void abort() noexcept override {
        cleanup();
        begun_ = false;
    }

private:
    void cleanup() noexcept {
        if (!temporary_name_.empty() && parent_fd_ >= 0) {
            (void)::unlinkat(parent_fd_, temporary_name_.c_str(), 0);
            temporary_name_.clear();
        }
        if (file_fd_ >= 0) {
            ::close(file_fd_);
            file_fd_ = -1;
        }
        if (parent_fd_ >= 0) {
            ::close(parent_fd_);
            parent_fd_ = -1;
        }
    }

    int root_fd_{-1};
    int parent_fd_{-1};
    int file_fd_{-1};
    std::string final_name_;
    std::string temporary_name_;
    std::uint64_t expected_size_{0};
    dev_t target_device_{0};
    ino_t target_inode_{0};
    bool target_existed_{false};
    bool replace_existing_{false};
    bool begun_{false};
    bool committed_{false};
};

}  // namespace

PosixFileSystemProvider::~PosixFileSystemProvider() {
    for (auto& root : roots_) {
        if (root.directory_fd >= 0) {
            ::close(root.directory_fd);
            root.directory_fd = -1;
        }
    }
}

const PosixFileSystemProvider::Root*
PosixFileSystemProvider::find_root(const std::string& id) const noexcept {
    const auto found = std::find_if(
        roots_.begin(), roots_.end(),
        [&id](const Root& root) { return root.id == id; });
    return found == roots_.end() ? nullptr : &*found;
}

Status PosixFileSystemProvider::add_root(
    const std::string& id, const std::string& display_name,
    StorageKind kind, const std::string& trusted_absolute_path,
    bool writable) {
    if (!valid_root_id(id) || display_name.empty() ||
        trusted_absolute_path.empty() || trusted_absolute_path.front() != '/' ||
        (trusted_absolute_path.size() > 1 && trusted_absolute_path.back() == '/')) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Root ID, label, or trusted absolute path is invalid");
    }
    if (find_root(id) != nullptr) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Storage root ID is already registered");
    }

    int fd = -1;
    if (trusted_absolute_path == "/") {
        fd = ::open("/", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    } else {
        const int filesystem_root_fd =
            ::open("/", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (filesystem_root_fd < 0) {
            return errno_status("Unable to open filesystem root");
        }
        const Status root_status = open_file_beneath(
            filesystem_root_fd, trusted_absolute_path.substr(1),
            O_RDONLY | O_DIRECTORY, 0, fd);
        ::close(filesystem_root_fd);
        if (!root_status.ok()) return root_status;
    }
    if (fd < 0) return errno_status("Unable to open trusted storage root");

    struct stat info {};
    if (::fstat(fd, &info) != 0 || !S_ISDIR(info.st_mode)) {
        const int saved_errno = errno;
        ::close(fd);
        errno = saved_errno;
        return Status::failure(ErrorCode::InvalidArgument,
                               "Registered storage root is not a directory");
    }

    roots_.push_back({id, display_name, kind, writable, fd});
    return Status::success();
}

Status PosixFileSystemProvider::enumerate_roots(
    std::vector<StorageRoot>& roots) {
    roots.clear();
    roots.reserve(roots_.size());
    for (const auto& root : roots_) {
        roots.push_back({root.id, root.display_name, root.kind, root.writable});
    }
    return Status::success();
}

Status PosixFileSystemProvider::list_directory(
    const std::string& root_id, const std::string& relative_path,
    std::vector<FileEntry>& entries) {
    entries.clear();
    const Root* root = find_root(root_id);
    if (root == nullptr) {
        return Status::failure(ErrorCode::NotFound, "Unknown storage root ID");
    }

    int directory_fd = -1;
    if (relative_path.empty()) {
        directory_fd = ::dup(root->directory_fd);
        if (directory_fd < 0) return errno_status("Unable to duplicate storage root");
    } else {
        const Status open_status = open_file_beneath(
            root->directory_fd, relative_path, O_RDONLY | O_DIRECTORY, 0,
            directory_fd);
        if (!open_status.ok()) return open_status;
    }

    DIR* directory = ::fdopendir(directory_fd);
    if (directory == nullptr) {
        const Status status = errno_status("Unable to enumerate storage directory");
        ::close(directory_fd);
        return status;
    }

    const int parent_fd = ::dirfd(directory);
    const bool parent_writable = root->writable &&
        (::faccessat(parent_fd, ".", W_OK, 0) == 0);
    Status result = Status::success();

    while (true) {
        errno = 0;
        dirent* item = ::readdir(directory);
        if (item == nullptr) {
            if (errno != 0) result = errno_status("Unable to read storage directory");
            break;
        }
        const std::string name(item->d_name);
        if (name == "." || name == ".." ||
            name.rfind(".mtp-explorer-tmp-", 0) == 0) {
            continue;
        }
        if (!validate_relative_path(name).ok() ||
            name.find('/') != std::string::npos) {
            continue;
        }

        struct stat info {};
        if (::fstatat(parent_fd, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
            if (errno == ENOENT) continue;
            result = errno_status("Unable to inspect directory entry");
            break;
        }
        if (S_ISLNK(info.st_mode) ||
            (!S_ISREG(info.st_mode) && !S_ISDIR(info.st_mode))) {
            continue;
        }

        const bool is_directory = S_ISDIR(info.st_mode);
        const int probe_fd = ::openat(
            parent_fd, name.c_str(),
            O_RDONLY | O_NOFOLLOW | (is_directory ? O_DIRECTORY : 0));
        const bool readable = probe_fd >= 0;
        if (probe_fd >= 0) ::close(probe_fd);

        if (entries.size() >= kMaximumDirectoryEntries) {
            result = Status::failure(ErrorCode::ResourceLimit,
                                     "Directory listing exceeds the 4096-entry limit");
            break;
        }

        FileEntry entry;
        entry.name = name;
        entry.path = relative_path.empty() ? name : relative_path + "/" + name;
        entry.object_id = entry.path;
        entry.kind = is_directory ? EntryKind::Directory : EntryKind::File;
        entry.readable = readable;
        entry.writable = is_directory
            ? (root->writable &&
               ::faccessat(parent_fd, name.c_str(), W_OK | X_OK, 0) == 0)
            : parent_writable;
        if (!is_directory) {
            entry.size_bytes = info.st_size < 0
                ? 0 : static_cast<std::uint64_t>(info.st_size);
            entry.size_known = info.st_size >= 0;
        }
        entries.push_back(std::move(entry));
    }

    ::closedir(directory);
    if (!result.ok()) entries.clear();
    else std::sort(entries.begin(), entries.end(),
                   [](const FileEntry& a, const FileEntry& b) {
                       return a.name < b.name;
                   });
    return result;
}

Status PosixFileSystemProvider::open_read(
    const std::string& root_id, const std::string& relative_path,
    std::unique_ptr<FileReader>& reader) {
    reader.reset();
    const Root* root = find_root(root_id);
    if (root == nullptr) {
        return Status::failure(ErrorCode::NotFound, "Unknown storage root ID");
    }

    int fd = -1;
    const Status open_status = open_file_beneath(
        root->directory_fd, relative_path, O_RDONLY, 0, fd);
    if (!open_status.ok()) return open_status;

    struct stat info {};
    if (::fstat(fd, &info) != 0) {
        const Status status = errno_status("Unable to inspect source file");
        ::close(fd);
        return status;
    }
    if (!S_ISREG(info.st_mode)) {
        ::close(fd);
        return Status::failure(ErrorCode::InvalidArgument,
                               "Source path is not a regular file");
    }

    reader = std::make_unique<PosixFileReader>(fd);
    return Status::success();
}

Status PosixFileSystemProvider::create_atomic_writer(
    const std::string& root_id,
    std::unique_ptr<AtomicFileWriter>& writer) {
    writer.reset();
    const Root* root = find_root(root_id);
    if (root == nullptr) {
        return Status::failure(ErrorCode::NotFound, "Unknown storage root ID");
    }
    if (!root->writable) {
        return Status::failure(ErrorCode::PermissionDenied,
                               "Storage root is configured as read-only");
    }

    auto candidate = std::make_unique<PosixAtomicFileWriter>(root->directory_fd);
    if (!candidate->valid()) {
        return errno_status("Unable to duplicate storage root for atomic writer");
    }
    writer = std::move(candidate);
    return Status::success();
}

}  // namespace mtp_explorer
