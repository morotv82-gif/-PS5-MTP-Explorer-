#include "mtp_explorer/controller_browser.hpp"

#include <cassert>
#include <memory>
#include <string>
#include <vector>

using namespace mtp_explorer;

class Provider final : public FileSystemProvider {
public:
    Status enumerate_roots(std::vector<StorageRoot>& roots) override {
        roots = {{"internal", "Console Storage", StorageKind::Internal, true}};
        return Status::success();
    }
    Status list_directory(const std::string&, const std::string& path,
                          std::vector<FileEntry>& entries) override {
        last_path = path;
        if (path.empty()) {
            entries = {
                {"Folder", "", "folder", EntryKind::Directory, 0, false, true, true},
                {"movie.mp4", "", "movie", EntryKind::File, 10, true, true, false}
            };
        } else {
            entries.clear();
        }
        return Status::success();
    }
    Status open_read(const std::string&, const std::string&,
                     std::unique_ptr<FileReader>&) override {
        return Status::failure(ErrorCode::NotImplemented, "unused");
    }
    Status create_atomic_writer(const std::string&,
                                std::unique_ptr<AtomicFileWriter>&) override {
        return Status::failure(ErrorCode::NotImplemented, "unused");
    }
    std::string last_path;
};

int main() {
    const BrowserButtonBindings buttons{1u, 2u, 4u, 8u, 16u};
    BrowserAction mapped = BrowserAction::MoveDown;
    assert(map_browser_button_press(1u, 0u, buttons, mapped));
    assert(mapped == BrowserAction::MoveUp);
    assert(!map_browser_button_press(1u, 1u, buttons, mapped)); // held: no repeat
    assert(map_browser_button_press(2u, 0u, buttons, mapped));
    assert(mapped == BrowserAction::MoveDown);
    assert(map_browser_button_press(4u | 8u, 0u, buttons, mapped));
    assert(mapped == BrowserAction::Back); // deterministic chord priority
    assert(!map_browser_button_press(1u, 0u, BrowserButtonBindings{1u,1u,4u,8u,16u}, mapped));
    const BrowserButtonBindings with_copy{1u,2u,4u,8u,16u,32u};
    assert(map_browser_button_press(32u, 0u, with_copy, mapped));
    assert(mapped == BrowserAction::Copy);
    assert(!map_browser_button_press(32u, 32u, with_copy, mapped));

    Provider provider;
    FileBrowserModel browser;
    assert(browser.load_roots(provider).ok());
    assert(browser.open_root(provider, "internal").ok());

    assert(dispatch_browser_action(BrowserAction::MoveDown, browser, provider).ok());
    assert(browser.selected_entry()->object_id == "movie");
    assert(dispatch_browser_action(BrowserAction::MoveUp, browser, provider).ok());
    assert(browser.selected_entry()->object_id == "folder");

    assert(dispatch_browser_action(BrowserAction::Confirm, browser, provider).ok());
    assert(provider.last_path == "Folder");
    assert(browser.entries().empty());

    assert(dispatch_browser_action(BrowserAction::Back, browser, provider).ok());
    assert(browser.current_path().empty());
    assert(browser.selected_entry()->object_id == "folder");

    assert(dispatch_browser_action(BrowserAction::Confirm, browser, provider).ok());
    assert(!dispatch_browser_action(BrowserAction::Confirm, browser, provider).ok());
    return 0;
}
