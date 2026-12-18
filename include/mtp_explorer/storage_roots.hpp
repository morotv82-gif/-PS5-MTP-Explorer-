#pragma once

#include "mtp_explorer/filesystem_provider.hpp"

namespace mtp_explorer {

// Validates provider-enumerated roots before they become selectable UI state.
// IDs remain opaque; they are never interpreted as filesystem paths.
Status validate_storage_roots(const std::vector<StorageRoot>& roots);

} // namespace mtp_explorer
