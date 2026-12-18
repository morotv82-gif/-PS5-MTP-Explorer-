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
