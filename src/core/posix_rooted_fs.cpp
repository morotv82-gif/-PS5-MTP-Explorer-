#include "mtp_explorer/posix_rooted_fs.hpp"

#include "mtp_explorer/safe_path.hpp"

#include <cerrno>
#include <fcntl.h>
#include <string>
#include <unistd.h>

namespace mtp_explorer {
namespace {

Status errno_status(const char* operation) {
    if (errno == EACCES || errno == EPERM) {
        return Status::failure(ErrorCode::PermissionDenied, operation);
    }
    if (errno == ENOENT || errno == ENOTDIR || errno == ELOOP) {
        return Status::failure(ErrorCode::InvalidArgument, operation);
    }
    return Status::failure(ErrorCode::IoError, operation);
}

} // namespace

Status open_file_beneath(int root_directory_fd,
                         const std::string& relative_path,
                         int open_flags,
                         unsigned int create_mode,
                         int& file_fd) {
    file_fd = -1;
    if (root_directory_fd < 0) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "A valid trusted root directory descriptor is required");
    }

    const auto validation = validate_relative_path(relative_path);
    if (!validation.ok()) return validation;

    int current_fd = ::dup(root_directory_fd);
    if (current_fd < 0) return errno_status("Unable to duplicate root directory descriptor");

    std::size_t start = 0;
    while (true) {
        const auto separator = relative_path.find('/', start);
        const bool final_component = separator == std::string::npos;
        const auto length = (final_component ? relative_path.size() : separator) - start;
        const std::string component = relative_path.substr(start, length);

        int next_fd = -1;
        if (final_component) {
            next_fd = ::openat(current_fd, component.c_str(),
                               open_flags | O_NOFOLLOW, static_cast<mode_t>(create_mode));
        } else {
            next_fd = ::openat(current_fd, component.c_str(),
                               O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        }

        const int saved_errno = errno;
        ::close(current_fd);
        if (next_fd < 0) {
            errno = saved_errno;
            return errno_status("Unable to open path component beneath storage root");
        }
        if (final_component) {
            file_fd = next_fd;
            return Status::success();
        }

        current_fd = next_fd;
        start = separator + 1;
    }
}

} // namespace mtp_explorer
