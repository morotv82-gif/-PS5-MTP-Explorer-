#pragma once

#include "mtp_explorer/result.hpp"

#include <string>

namespace mtp_explorer {

// POSIX descriptor-relative open that keeps every path component beneath an
// already-opened trusted root directory. Symlinks are rejected at every level.
// The caller owns and must close the returned descriptor.
Status open_file_beneath(int root_directory_fd,
                         const std::string& relative_path,
                         int open_flags,
                         unsigned int create_mode,
                         int& file_fd);

} // namespace mtp_explorer
