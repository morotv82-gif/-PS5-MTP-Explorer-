#include "mtp_explorer/file_browser_model.hpp"

#include "mtp_explorer/safe_path.hpp"
#include "mtp_explorer/storage_roots.hpp"

#include <algorithm>
#include <utility>

namespace mtp_explorer {

Status FileBrowserModel::load_roots(FileSystemProvider& provider) {
    std::vector<StorageRoot> next;
    Status status = provider.enumerate_roots(next);
    if (!status.ok()) return status;
    status = validate_storage_roots(next);
    if (!status.ok()) return status;
    roots_ = std::move(next);
    if (!selected_root_id_.empty()) {
        const auto it = std::find_if(roots_.begin(), roots_.end(), [this](const StorageRoot& root) {
            return root.id == selected_root_id_;
        });
        if (it == roots_.end()) {
            root_id_.clear();
            current_path_.clear();
            entries_.clear();
            selected_root_id_.clear();
            selected_object_id_.clear();
            parent_selection_stack_.clear();
            selected_index_ = 0;
        }
    }
    return Status::success();
}

Status FileBrowserModel::open_root(FileSystemProvider& provider,
                                   const std::string& root_id) {
    const auto it = std::find_if(roots_.begin(), roots_.end(), [&root_id](const StorageRoot& root) {
        return root.id == root_id;
    });
    if (it == roots_.end())
        return Status::failure(ErrorCode::InvalidArgument, "Unknown storage root");

    const std::string previous_root = root_id_;
    const std::string previous_selected_root = selected_root_id_;
    const std::string previous_path = current_path_;
    const std::string previous_object = selected_object_id_;
    const auto previous_stack = parent_selection_stack_;
    root_id_ = root_id;
    selected_root_id_ = root_id;
    current_path_.clear();
    Status status = load_directory(provider, {}, {});
    if (!status.ok()) {
        root_id_ = previous_root;
        selected_root_id_ = previous_selected_root;
        current_path_ = previous_path;
        selected_object_id_ = previous_object;
        parent_selection_stack_ = previous_stack;
        return status;
    }
    parent_selection_stack_.clear();
    return Status::success();
}

Status FileBrowserModel::refresh(FileSystemProvider& provider) {
    if (root_id_.empty())
        return Status::failure(ErrorCode::InvalidArgument, "Select a storage root first");
    return load_directory(provider, current_path_, selected_object_id_);
}

Status FileBrowserModel::enter_selected_directory(FileSystemProvider& provider) {
    const FileEntry* entry = selected_entry();
    if (!entry || entry->kind != EntryKind::Directory)
        return Status::failure(ErrorCode::InvalidArgument, "The selected item is not a directory");

    std::string next_path = entry->path;
    if (next_path.empty()) {
        next_path = current_path_.empty() ? entry->name : current_path_ + "/" + entry->name;
    }
    const Status valid = validate_relative_path(next_path);
    if (!valid.ok()) return valid;
    const std::string parent_selection = selected_object_id_;
    Status status = load_directory(provider, next_path, {});
    if (status.ok()) parent_selection_stack_.push_back(parent_selection);
    return status;
}

Status FileBrowserModel::go_up(FileSystemProvider& provider) {
    if (root_id_.empty())
        return Status::failure(ErrorCode::InvalidArgument, "Select a storage root first");
    if (current_path_.empty()) return Status::success();

    const auto slash = current_path_.find_last_of('/');
    const std::string parent = slash == std::string::npos
        ? std::string{} : current_path_.substr(0, slash);
    const std::string restore_object = parent_selection_stack_.empty()
        ? std::string{} : parent_selection_stack_.back();
    Status status = load_directory(provider, parent, restore_object);
    if (status.ok() && !parent_selection_stack_.empty())
        parent_selection_stack_.pop_back();
    return status;
}

bool FileBrowserModel::move_selection(int delta) noexcept {
    if (entries_.empty() || delta == 0) return false;
    const auto current = static_cast<long long>(selected_index_);
    const auto last = static_cast<long long>(entries_.size() - 1);
    const auto next = std::clamp(current + static_cast<long long>(delta), 0LL, last);
    if (next == current) return false;
    selected_index_ = static_cast<std::size_t>(next);
    selected_object_id_ = entries_[selected_index_].object_id;
    return true;
}

const StorageRoot* FileBrowserModel::selected_root() const noexcept {
    const auto it = std::find_if(roots_.begin(), roots_.end(), [this](const StorageRoot& root) {
        return root.id == selected_root_id_;
    });
    return it == roots_.end() ? nullptr : &*it;
}

const FileEntry* FileBrowserModel::selected_entry() const noexcept {
    return selected_index_ < entries_.size() ? &entries_[selected_index_] : nullptr;
}

Status FileBrowserModel::load_directory(FileSystemProvider& provider,
                                        const std::string& path,
                                        const std::string& preserve_object_id) {
    if (root_id_.empty())
        return Status::failure(ErrorCode::InvalidArgument, "Select a storage root first");
    if (!path.empty()) {
        const Status valid = validate_relative_path(path);
        if (!valid.ok()) return valid;
    }

    std::vector<FileEntry> next;
    Status status = provider.list_directory(root_id_, path, next);
    if (!status.ok()) return status;

    std::stable_sort(next.begin(), next.end(), [](const FileEntry& a, const FileEntry& b) {
        if (a.kind != b.kind) return a.kind == EntryKind::Directory;
        return a.name < b.name;
    });

    std::size_t next_index = 0;
    if (!preserve_object_id.empty()) {
        const auto it = std::find_if(next.begin(), next.end(), [&preserve_object_id](const FileEntry& entry) {
            return entry.object_id == preserve_object_id;
        });
        if (it != next.end())
            next_index = static_cast<std::size_t>(std::distance(next.begin(), it));
    }

    entries_ = std::move(next);
    current_path_ = path;
    selected_index_ = entries_.empty() ? 0 : next_index;
    selected_object_id_ = entries_.empty() ? std::string{} : entries_[selected_index_].object_id;
    return Status::success();
}

} // namespace mtp_explorer
