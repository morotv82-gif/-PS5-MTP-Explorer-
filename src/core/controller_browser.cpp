#include "mtp_explorer/controller_browser.hpp"

namespace mtp_explorer {

bool map_browser_button_press(std::uint32_t current_buttons,
                              std::uint32_t previous_buttons,
                              const BrowserButtonBindings& bindings,
                              BrowserAction& action) noexcept {
    const std::uint32_t masks[] = {
        bindings.move_up, bindings.move_down, bindings.confirm,
        bindings.back, bindings.refresh, bindings.copy
    };
    std::uint32_t used = 0;
    for (std::size_t i = 0; i < sizeof(masks) / sizeof(masks[0]); ++i) {
        const std::uint32_t mask = masks[i];
        if (mask == 0) {
            if (i < 5) return false;
            continue;
        }
        if ((mask & (mask - 1)) != 0 || (used & mask) != 0)
            return false;
        used |= mask;
    }

    const std::uint32_t pressed = current_buttons & ~previous_buttons;
    if (pressed & bindings.back) { action = BrowserAction::Back; return true; }
    if (pressed & bindings.confirm) { action = BrowserAction::Confirm; return true; }
    if (bindings.copy && (pressed & bindings.copy)) { action = BrowserAction::Copy; return true; }
    if (pressed & bindings.refresh) { action = BrowserAction::Refresh; return true; }
    if (pressed & bindings.move_up) { action = BrowserAction::MoveUp; return true; }
    if (pressed & bindings.move_down) { action = BrowserAction::MoveDown; return true; }
    return false;
}

Status dispatch_browser_action(BrowserAction action,
                                FileBrowserModel& browser,
                                FileSystemProvider& provider) {
    switch (action) {
    case BrowserAction::MoveUp:
        browser.move_selection(-1);
        return Status::success();
    case BrowserAction::MoveDown:
        browser.move_selection(1);
        return Status::success();
    case BrowserAction::Confirm: {
        const FileEntry* selected = browser.selected_entry();
        if (!selected)
            return Status::failure(ErrorCode::InvalidArgument, "No file entry is selected");
        if (selected->kind != EntryKind::Directory)
            return Status::failure(ErrorCode::NotImplemented,
                                   "Opening files is not available in the browser core");
        return browser.enter_selected_directory(provider);
    }
    case BrowserAction::Back:
        return browser.go_up(provider);
    case BrowserAction::Refresh:
        return browser.refresh(provider);
    case BrowserAction::Copy:
        return Status::failure(ErrorCode::NotImplemented,
                               "Copy requires a destination root selection");
    }
    return Status::failure(ErrorCode::InvalidArgument, "Unknown browser action");
}

} // namespace mtp_explorer
