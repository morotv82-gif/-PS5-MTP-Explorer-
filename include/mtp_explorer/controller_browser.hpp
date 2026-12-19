#pragma once

#include "mtp_explorer/file_browser_model.hpp"

#include <cstdint>

namespace mtp_explorer {

// Logical actions only: the PS5 input adapter maps controller buttons to these.
// Keeping button constants out of the core avoids assuming an unverified PS5 ABI.
enum class BrowserAction {
    MoveUp,
    MoveDown,
    Confirm,
    Back,
    Refresh,
    Copy
};

// The PS5 adapter supplies masks from its verified controller ABI. This core
// mapper emits one action per newly pressed button and never repeats while held.
struct BrowserButtonBindings {
    std::uint32_t move_up{0};
    std::uint32_t move_down{0};
    std::uint32_t confirm{0};
    std::uint32_t back{0};
    std::uint32_t refresh{0};
    // Optional: zero disables copy for adapters that do not expose this button.
    std::uint32_t copy{0};
};

bool map_browser_button_press(std::uint32_t current_buttons,
                              std::uint32_t previous_buttons,
                              const BrowserButtonBindings& bindings,
                              BrowserAction& action) noexcept;

Status dispatch_browser_action(BrowserAction action,
                                FileBrowserModel& browser,
                                FileSystemProvider& provider);

} // namespace mtp_explorer
