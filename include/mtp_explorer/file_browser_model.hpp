#pragma once

#include "mtp_explorer/filesystem_provider.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace mtp_explorer {

// Provider-neutral state for the PS5 controller-driven storage browser.
// The UI can map buttons to selection movement, open, back, and refresh.
class FileBrowserModel {
public:
    Status load_roots(FileSystemProvider& provider);
    Status open_root(FileSystemProvider& provider, const std::string& root_id);
    Status refresh(FileSystemProvider& provider);
    Status enter_selected_directory(FileSystemProvider& provider);
    Status go_up(FileSystemProvider& provider);

    bool move_selection(int delta) noexcept;
    const StorageRoot* selected_root() const noexcept;
    const FileEntry* selected_entry() const noexcept;

    const std::vector<StorageRoot>& roots() const noexcept { return roots_; }
    const std::vector<FileEntry>& entries() const noexcept { return entries_; }
    const std::string& current_path() const noexcept { return current_path_; }
    const std::string& current_root_id() const noexcept { return root_id_; }
    std::size_t selected_index() const noexcept { return selected_index_; }
    bool has_open_root() const noexcept { return !root_id_.empty(); }

private:
    Status load_directory(FileSystemProvider& provider,
                          const std::string& path,
                          const std::string& preserve_object_id);

    std::vector<StorageRoot> roots_;
    std::vector<FileEntry> entries_;
    std::string root_id_;
    std::string current_path_;
    std::string selected_root_id_;
    std::string selected_object_id_;
    // Object IDs of directories selected in each parent before navigating down.
    std::vector<std::string> parent_selection_stack_;
    std::size_t selected_index_{0};
};

} // namespace mtp_explorer
