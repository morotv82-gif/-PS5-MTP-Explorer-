#include "mtp_explorer/controller_browser.hpp"

namespace mtp_explorer {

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
    }
    return Status::failure(ErrorCode::InvalidArgument, "Unknown browser action");
}

} // namespace mtp_explorer
