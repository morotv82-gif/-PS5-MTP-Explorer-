#pragma once

#include "mtp_explorer/file_browser_model.hpp"

namespace mtp_explorer {

// Logical actions only: the PS5 input adapter maps controller buttons to these.
// Keeping button constants out of the core avoids assuming an unverified PS5 ABI.
enum class BrowserAction {
    MoveUp,
    MoveDown,
    Confirm,
    Back,
    Refresh
};

Status dispatch_browser_action(BrowserAction action,
                                FileBrowserModel& browser,
                                FileSystemProvider& provider);

} // namespace mtp_explorer
