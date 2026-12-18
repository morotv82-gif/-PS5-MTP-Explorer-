#pragma once

#include "mtp_explorer/result.hpp"

#include <cstddef>
#include <string>

namespace mtp_explorer {

// Validates an untrusted, root-relative UTF-8 path. The platform adapter must
// still enforce containment after resolving symlinks/reparse points.
Status validate_relative_path(const std::string& path);

} // namespace mtp_explorer
