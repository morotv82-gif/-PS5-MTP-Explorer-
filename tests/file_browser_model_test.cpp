#include "mtp_explorer/file_browser_model.hpp"

#include <cassert>
#include <memory>
#include <string>
#include <vector>

using namespace mtp_explorer;

class FakeProvider final : public FileSystemProvider {
public:
    Status enumerate_roots(std::vector<StorageRoot>& roots) override {
        roots = {{"internal", "Console Storage", StorageKind::Internal, true}};
        return Status::success();
    }
    Status list_directory(const std::string& root, const std::string& path,
                          std::vector<FileEntry>& entries) override {
        if (root != "internal")
            return Status::failure(ErrorCode::InvalidArgument, "bad root");
        last_path = path;
        if (fail_listing)
            return Status::failure(ErrorCode::IoError, "injected listing failure");
        if (path.empty()) {
            entries = {
                {"zeta.txt", "", "file-z", EntryKind::File, 3, true, true, false},
                {"Movies", "", "dir-m", EntryKind::Directory, 0, false, true, true},
                {"Alpha", "", "dir-a", EntryKind::Directory, 0, false, true, true}
            };
        } else if (path == "Alpha") {
            entries = {
                {"inside.bin", "", "inside", EntryKind::File, 8, true, true, false},
                {"second.bin", "", "second", EntryKind::File, 4, true, true, false}
            };
        } else {
            entries.clear();
        }
        return Status::success();
    }
    Status open_read(const std::string&, const std::string&,
                     std::unique_ptr<FileReader>&) override {
        return Status::failure(ErrorCode::NotImplemented, "not used in model test");
    }
    Status create_atomic_writer(const std::string&,
                                std::unique_ptr<AtomicFileWriter>&) override {
        return Status::failure(ErrorCode::NotImplemented, "not used in model test");
    }
    std::string last_path;
    bool fail_listing{false};
};

int main() {
    FakeProvider provider;
    FileBrowserModel browser;
    assert(browser.load_roots(provider).ok());
    assert(browser.roots().size() == 1);
    assert(browser.open_root(provider, "internal").ok());
    assert(browser.entries().size() == 3);
    assert(browser.entries()[0].name == "Alpha");
    assert(browser.entries()[1].name == "Movies");
    assert(browser.selected_entry()->object_id == "dir-a");

    assert(browser.enter_selected_directory(provider).ok());
    assert(provider.last_path == "Alpha");
    assert(browser.current_path() == "Alpha");
    assert(browser.entries().size() == 1);
    assert(browser.selected_entry()->name == "inside.bin");
    assert(browser.move_selection(1));
    assert(browser.selected_entry()->name == "second.bin");
    assert(browser.go_up(provider).ok());
    assert(browser.current_path().empty());
    // Back restores the directory we entered, even after selection moved elsewhere.
    assert(browser.selected_entry()->object_id == "dir-a");

    assert(browser.move_selection(1));
    assert(browser.selected_entry()->object_id == "dir-m");
    provider.fail_listing = true;
    assert(!browser.refresh(provider).ok());
    assert(browser.entries().size() == 3);
    assert(browser.selected_entry()->object_id == "dir-m");

    assert(!browser.open_root(provider, "../bad").ok());
    assert(browser.has_open_root());
}
