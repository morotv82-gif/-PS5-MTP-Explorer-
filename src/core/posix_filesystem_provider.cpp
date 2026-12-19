#include "mtp_explorer/posix_filesystem_provider.hpp"

#include "mtp_explorer/posix_rooted_fs.hpp"
#include "mtp_explorer/safe_path.hpp"
#include "mtp_explorer/storage_roots.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace mtp_explorer {
namespace {

void append_completion_warning(Status& status, const char* message) {
    if (status.code == ErrorCode::None) {
        status = Status::completed_with_warning(message);
    } else {
        status.message += "; ";
        status.message += message;
    }
}

Status errno_status(const char* operation) {
    const int error = errno;
    if (error == EACCES || error == EPERM)
        return Status::failure(ErrorCode::PermissionDenied, operation);
    if (error == ENOENT || error == ENOTDIR || error == ELOOP ||
        error == EINVAL || error == ENAMETOOLONG)
        return Status::failure(ErrorCode::InvalidArgument, operation);
    return Status::failure(ErrorCode::IoError, operation);
}

Status open_directory_beneath(int root_fd, const std::string& relative_path,
                              int& directory_fd) {
    directory_fd = -1;
    if (relative_path.empty()) {
        directory_fd = ::dup(root_fd);
        if (directory_fd < 0)
            return errno_status("Unable to duplicate storage root descriptor");
        return Status::success();
    }
    return open_file_beneath(root_fd, relative_path,
                             O_RDONLY | O_DIRECTORY, 0, directory_fd);
}

class PosixFileReader final : public FileReader {
public:
    explicit PosixFileReader(int fd) noexcept : fd_(fd) {}
    ~PosixFileReader() override { if (fd_ >= 0) (void)::close(fd_); }

    Status read(std::uint8_t* buffer, std::size_t capacity,
                std::size_t& bytes_read) override {
        bytes_read = 0;
        if (fd_ < 0 || (!buffer && capacity))
            return Status::failure(ErrorCode::InvalidArgument,
                                   "POSIX file reader is not open");
        ssize_t count;
        do {
            count = ::read(fd_, buffer, capacity);
        } while (count < 0 && errno == EINTR);
        if (count < 0) return errno_status("Reading file beneath storage root failed");
        bytes_read = static_cast<std::size_t>(count);
        return Status::success();
    }

private:
    int fd_{-1};
};

class PosixAtomicWriter final : public AtomicFileWriter {
public:
    PosixAtomicWriter(int root_fd, bool writable,
                      PosixFileSystemOperations operations) noexcept
        : root_fd_(::dup(root_fd)), writable_(writable), operations_(operations) {}
    ~PosixAtomicWriter() override {
        abort();
        if (root_fd_ >= 0) (void)::close(root_fd_);
    }

    bool valid() const noexcept { return root_fd_ >= 0; }

    Status begin(const std::string& relative_path, std::uint64_t expected_size,
                 bool replace_existing) override {
        abort();
        if (root_fd_ < 0)
            return Status::failure(ErrorCode::IoError,
                                   "Unable to duplicate the storage root descriptor");
        if (!writable_)
            return Status::failure(ErrorCode::PermissionDenied,
                                   "Selected storage root is read-only");
        const Status validation = validate_relative_path(relative_path);
        if (!validation.ok()) return validation;

        const std::size_t separator = relative_path.find_last_of('/');
        final_name_ = separator == std::string::npos
            ? relative_path : relative_path.substr(separator + 1);
        const std::string parent_path = separator == std::string::npos
            ? std::string{} : relative_path.substr(0, separator);
        if (final_name_.empty())
            return Status::failure(ErrorCode::InvalidArgument,
                                   "Destination filename is empty");

        Status parent_status = open_directory_beneath(root_fd_, parent_path, parent_fd_);
        if (!parent_status.ok()) return parent_status;
        const auto fail_begin = [this](Status failure) {
            abort();
            return failure;
        };

        struct stat existing{};
        if (::fstatat(parent_fd_, final_name_.c_str(), &existing,
                      AT_SYMLINK_NOFOLLOW) == 0) {
            if (!replace_existing)
                return fail_begin(Status::failure(ErrorCode::IoError,
                                       "Destination already exists; overwrite is disabled"));
            if (!S_ISREG(existing.st_mode))
                return fail_begin(Status::failure(ErrorCode::InvalidArgument,
                                       "Only regular files can be replaced"));
        } else if (errno != ENOENT) {
            return fail_begin(errno_status("Unable to inspect destination before writing"));
        }

        static std::atomic<std::uint64_t> next_temporary_id{1};
        bool created = false;
        for (unsigned attempt = 0; attempt < 32; ++attempt) {
            const std::uint64_t id =
                next_temporary_id.fetch_add(1, std::memory_order_relaxed);
            temporary_name_ = ".mtp-upload-" + std::to_string(::getpid()) +
                              "-" + std::to_string(id);
            fd_ = ::openat(parent_fd_, temporary_name_.c_str(),
                           O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
            if (fd_ >= 0) {
                created = true;
                break;
            }
            if (errno != EEXIST)
                return fail_begin(errno_status("Unable to create temporary file in destination directory"));
        }
        if (!created)
            return fail_begin(Status::failure(ErrorCode::IoError,
                                   "Unable to allocate a unique temporary destination file"));

        expected_size_ = expected_size;
        written_ = 0;
        replace_existing_ = replace_existing;
        begun_ = true;
        return Status::success();
    }

    Status write(const std::uint8_t* data, std::size_t size,
                 std::size_t& bytes_written) override {
        bytes_written = 0;
        if (!begun_ || fd_ < 0 || (size && !data))
            return Status::failure(ErrorCode::InvalidArgument,
                                   "POSIX atomic writer is not active");
        if (size > expected_size_ - written_)
            return Status::failure(ErrorCode::IoError,
                                   "Write exceeds the declared destination size");

        while (bytes_written < size) {
            const ssize_t count = ::write(fd_, data + bytes_written,
                                          size - bytes_written);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0)
                return errno_status("Writing temporary destination file failed");
            bytes_written += static_cast<std::size_t>(count);
            written_ += static_cast<std::uint64_t>(count);
        }
        return Status::success();
    }

    Status commit() override {
        if (!begun_ || fd_ < 0 || parent_fd_ < 0)
            return Status::failure(ErrorCode::InvalidArgument,
                                   "POSIX atomic writer is not active");
        if (written_ != expected_size_)
            return Status::failure(ErrorCode::IoError,
                                   "Written byte count differs from declared file size");
        if (sync_fd(fd_) < 0)
            return errno_status("Flushing temporary destination file failed");
        if (::close(fd_) < 0) {
            fd_ = -1;
            return errno_status("Closing temporary destination file failed");
        }
        fd_ = -1;

        Status result = Status::success();
        bool cleanup_pending = false;
        if (replace_existing_) {
            if (::renameat(parent_fd_, temporary_name_.c_str(),
                           parent_fd_, final_name_.c_str()) < 0) {
                const Status error =
                    errno_status("Atomically replacing destination file failed");
                abort();
                return error;
            }
            temporary_name_.clear();
        } else {
            if (::linkat(parent_fd_, temporary_name_.c_str(),
                         parent_fd_, final_name_.c_str(), 0) < 0) {
                const Status error =
                    errno_status("Publishing destination without overwrite failed");
                abort();
                return error;
            }
            // linkat is the publication point. Preserve the staging name and
            // parent descriptor if cleanup fails so abort()/destruction can retry.
            if (unlink_at(parent_fd_, temporary_name_.c_str(), 0) == 0) {
                temporary_name_.clear();
            } else {
                cleanup_pending = true;
                append_completion_warning(result,
                    "Destination was published, but its temporary staging name could not be removed");
            }
        }

        begun_ = false;
        written_ = 0;
        expected_size_ = 0;
        if (sync_fd(parent_fd_) < 0)
            append_completion_warning(result,
                "Destination was published, but syncing its directory failed; crash durability is uncertain");
        if (!cleanup_pending) {
            if (::close(parent_fd_) < 0)
                append_completion_warning(result,
                    "Destination was published, but closing its directory descriptor failed");
            parent_fd_ = -1;
        }
        final_name_.clear();
        return result;
    }

    void abort() noexcept override {
        if (fd_ >= 0) {
            (void)::close(fd_);
            fd_ = -1;
        }
        if (parent_fd_ >= 0 && !temporary_name_.empty())
            (void)unlink_at(parent_fd_, temporary_name_.c_str(), 0);
        if (parent_fd_ >= 0) {
            (void)::close(parent_fd_);
            parent_fd_ = -1;
        }
        temporary_name_.clear();
        final_name_.clear();
        begun_ = false;
        written_ = 0;
        expected_size_ = 0;
    }

private:
    int sync_fd(int fd) const noexcept {
        return operations_.fsync_fn
            ? operations_.fsync_fn(operations_.context, fd) : ::fsync(fd);
    }

    int unlink_at(int directory_fd, const char* path, int flags) const noexcept {
        return operations_.unlinkat_fn
            ? operations_.unlinkat_fn(operations_.context, directory_fd, path, flags)
            : ::unlinkat(directory_fd, path, flags);
    }

    int root_fd_{-1};
    int parent_fd_{-1};
    int fd_{-1};
    bool writable_{false};
    bool replace_existing_{false};
    bool begun_{false};
    PosixFileSystemOperations operations_{};
    std::string temporary_name_;
    std::string final_name_;
    std::uint64_t expected_size_{0};
    std::uint64_t written_{0};
};

} // namespace

Status PosixFileSystemProvider::create(
    const std::vector<PosixStorageRootConfig>& configs,
    std::unique_ptr<PosixFileSystemProvider>& provider,
    const PosixFileSystemOperations* operations) {
    provider.reset();
    std::vector<StorageRoot> descriptions;
    descriptions.reserve(configs.size());
    for (const auto& config : configs) {
        descriptions.push_back({config.id, config.display_name,
                                config.kind, config.writable});
    }
    Status valid = validate_storage_roots(descriptions);
    if (!valid.ok()) return valid;

    std::unique_ptr<PosixFileSystemProvider> created(
        new PosixFileSystemProvider());
    if (operations) created->operations_ = *operations;
    for (std::size_t i = 0; i < configs.size(); ++i) {
        const auto& config = configs[i];
        if (config.root_directory_fd < 0)
            return Status::failure(ErrorCode::InvalidArgument,
                                   "A trusted root directory descriptor is required");
        struct stat info{};
        if (::fstat(config.root_directory_fd, &info) < 0)
            return errno_status("Unable to inspect trusted storage root");
        if (!S_ISDIR(info.st_mode))
            return Status::failure(ErrorCode::InvalidArgument,
                                   "Storage root descriptor is not a directory");
        const int duplicate = ::dup(config.root_directory_fd);
        if (duplicate < 0)
            return errno_status("Unable to duplicate trusted storage root");
        created->roots_.push_back({descriptions[i], duplicate});
    }
    provider = std::move(created);
    return Status::success();
}

PosixFileSystemProvider::~PosixFileSystemProvider() {
    for (auto& root : roots_) {
        if (root.fd >= 0) (void)::close(root.fd);
        root.fd = -1;
    }
}

const PosixFileSystemProvider::Root*
PosixFileSystemProvider::find_root(const std::string& root_id) const noexcept {
    for (const auto& root : roots_) {
        if (root.info.id == root_id) return &root;
    }
    return nullptr;
}

Status PosixFileSystemProvider::enumerate_roots(std::vector<StorageRoot>& roots) {
    std::vector<StorageRoot> next;
    next.reserve(roots_.size());
    for (const auto& root : roots_) next.push_back(root.info);
    roots = std::move(next);
    return Status::success();
}

Status PosixFileSystemProvider::list_directory(
    const std::string& root_id, const std::string& relative_path,
    std::vector<FileEntry>& entries) {
    const Root* root = find_root(root_id);
    if (!root)
        return Status::failure(ErrorCode::InvalidArgument, "Unknown POSIX storage root");
    if (!relative_path.empty()) {
        const Status valid = validate_relative_path(relative_path);
        if (!valid.ok()) return valid;
    }

    int directory_fd = -1;
    Status directory_status = open_directory_beneath(root->fd, relative_path, directory_fd);
    if (!directory_status.ok()) return directory_status;
    DIR* directory = ::fdopendir(directory_fd);
    if (!directory) {
        const Status error = errno_status("Unable to enumerate storage directory");
        (void)::close(directory_fd);
        return error;
    }

    std::vector<FileEntry> next;
    int read_error = 0;
    for (;;) {
        errno = 0;
        dirent* item = ::readdir(directory);
        if (!item) {
            read_error = errno;
            break;
        }
        if (item->d_name[0] == '.' &&
            (item->d_name[1] == 0 ||
             (item->d_name[1] == '.' && item->d_name[2] == 0)))
            continue;
        const std::string name(item->d_name);
        if (!validate_relative_path(name).ok()) continue;

        struct stat info{};
        if (::fstatat(::dirfd(directory), item->d_name, &info,
                      AT_SYMLINK_NOFOLLOW) < 0) {
            if (errno == ENOENT) continue;
            const Status error = errno_status("Unable to inspect directory entry");
            (void)::closedir(directory);
            return error;
        }
        if (!S_ISREG(info.st_mode) && !S_ISDIR(info.st_mode)) continue;

        FileEntry entry{};
        entry.name = name;
        entry.path = relative_path.empty() ? name : relative_path + "/" + name;
        entry.object_id = entry.path;
        entry.kind = S_ISDIR(info.st_mode) ? EntryKind::Directory : EntryKind::File;
        entry.size_known = S_ISREG(info.st_mode) && info.st_size >= 0;
        entry.size_bytes = entry.size_known
            ? static_cast<std::uint64_t>(info.st_size) : 0;
        entry.readable = S_ISDIR(info.st_mode) ||
            (info.st_mode & (S_IRUSR | S_IRGRP | S_IROTH)) != 0;
        const bool mode_writable =
            (info.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) != 0;
        const bool directory_searchable =
            (info.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0;
        entry.writable = root->info.writable && mode_writable &&
            (!S_ISDIR(info.st_mode) || directory_searchable);
        next.push_back(std::move(entry));
    }
    (void)::closedir(directory);
    if (read_error != 0) {
        errno = read_error;
        return errno_status("Reading directory entries failed");
    }

    std::sort(next.begin(), next.end(),
              [](const FileEntry& a, const FileEntry& b) { return a.name < b.name; });
    entries = std::move(next);
    return Status::success();
}

Status PosixFileSystemProvider::open_read(
    const std::string& root_id, const std::string& relative_path,
    std::unique_ptr<FileReader>& reader) {
    reader.reset();
    const Root* root = find_root(root_id);
    if (!root)
        return Status::failure(ErrorCode::InvalidArgument, "Unknown POSIX storage root");
    const Status valid = validate_relative_path(relative_path);
    if (!valid.ok()) return valid;

    int fd = -1;
    Status status = open_file_beneath(root->fd, relative_path, O_RDONLY, 0, fd);
    if (!status.ok()) return status;
    struct stat info{};
    if (::fstat(fd, &info) < 0) {
        const Status error = errno_status("Unable to inspect source file");
        (void)::close(fd);
        return error;
    }
    if (!S_ISREG(info.st_mode)) {
        (void)::close(fd);
        return Status::failure(ErrorCode::InvalidArgument,
                               "Requested source is not a regular file");
    }
    reader.reset(new PosixFileReader(fd));
    return Status::success();
}

Status PosixFileSystemProvider::create_atomic_writer(
    const std::string& root_id,
    std::unique_ptr<AtomicFileWriter>& writer) {
    writer.reset();
    const Root* root = find_root(root_id);
    if (!root)
        return Status::failure(ErrorCode::InvalidArgument, "Unknown POSIX storage root");
    if (!root->info.writable)
        return Status::failure(ErrorCode::PermissionDenied, "Selected POSIX storage root is read-only");
    std::unique_ptr<PosixAtomicWriter> created(
        new PosixAtomicWriter(root->fd, root->info.writable, operations_));
    if (!created->valid())
        return Status::failure(ErrorCode::IoError,
                               "Unable to duplicate the selected storage root descriptor");
    writer = std::move(created);
    return Status::success();
}

Status PosixFileSystemProvider::create_directory(
    const std::string& root_id, const std::string& relative_path) {
    const Root* root = find_root(root_id);
    if (!root)
        return Status::failure(ErrorCode::InvalidArgument, "Unknown POSIX storage root");
    if (!root->info.writable)
        return Status::failure(ErrorCode::PermissionDenied, "Selected POSIX storage root is read-only");
    const Status valid = validate_relative_path(relative_path);
    if (!valid.ok()) return valid;

    const std::size_t separator = relative_path.find_last_of('/');
    const std::string name = separator == std::string::npos
        ? relative_path : relative_path.substr(separator + 1);
    const std::string parent_path = separator == std::string::npos
        ? std::string{} : relative_path.substr(0, separator);
    if (name.empty())
        return Status::failure(ErrorCode::InvalidArgument, "Directory name is empty");

    int parent_fd = -1;
    Status parent = open_directory_beneath(root->fd, parent_path, parent_fd);
    if (!parent.ok()) return parent;

    struct stat existing{};
    if (::fstatat(parent_fd, name.c_str(), &existing, AT_SYMLINK_NOFOLLOW) == 0) {
        (void)::close(parent_fd);
        if (S_ISDIR(existing.st_mode)) return Status::success();
        return Status::failure(ErrorCode::IoError,
                               "Destination exists and is not a directory");
    }
    if (errno != ENOENT) {
        const Status error = errno_status("Unable to inspect destination directory");
        (void)::close(parent_fd);
        return error;
    }

    if (::mkdirat(parent_fd, name.c_str(), 0700) < 0) {
        if (errno == EEXIST) {
            if (::fstatat(parent_fd, name.c_str(), &existing, AT_SYMLINK_NOFOLLOW) == 0 &&
                S_ISDIR(existing.st_mode)) {
                (void)::close(parent_fd);
                return Status::success();
            }
        }
        const Status error = errno_status("Unable to create destination directory");
        (void)::close(parent_fd);
        return error;
    }

    // Verify the newly created entry without following a raced-in symlink.
    const int created_fd = ::openat(parent_fd, name.c_str(),
                                    O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (created_fd < 0) {
        const Status error = errno_status("Unable to verify created directory");
        (void)::close(parent_fd);
        return error;
    }
    (void)::close(created_fd);
    Status result = Status::success();
    const int sync_result = operations_.fsync_fn
        ? operations_.fsync_fn(operations_.context, parent_fd) : ::fsync(parent_fd);
    if (sync_result < 0)
        append_completion_warning(result,
            "Directory was created, but syncing its parent failed; crash durability is uncertain");
    if (::close(parent_fd) < 0)
        append_completion_warning(result,
            "Directory was created, but closing its parent descriptor failed");
    return result;
}

} // namespace mtp_explorer
