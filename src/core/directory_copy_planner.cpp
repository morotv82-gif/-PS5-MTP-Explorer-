#include "mtp_explorer/directory_copy_planner.hpp"
#include "mtp_explorer/file_operations.hpp"
#include "mtp_explorer/file_copy_service.hpp"
#include "mtp_explorer/safe_path.hpp"
#include <algorithm>
#include <set>
#include <utility>
namespace mtp_explorer {
namespace {
struct PendingDirectory {
    std::string source_path;
    std::string destination_path;
    std::size_t depth{0};
    bool destination_exists{false};
};
std::string join_path(const std::string& parent, const std::string& child) {
    return parent.empty() ? child : parent + "/" + child;
}
const FileEntry* find_entry(const std::vector<FileEntry>& entries,
                            const std::string& name) {
    for (const auto& entry : entries) if (entry.name == name) return &entry;
    return nullptr;
}
}
Status plan_directory_copy(
    FileSystemProvider& source_provider, const std::string& source_root_id,
    const std::string& source_directory,
    FileSystemProvider& destination_provider, const std::string& destination_root_id,
    bool destination_root_writable, const std::string& destination_directory,
    const DirectoryCopyLimits& limits, DirectoryCopyPlan& plan,
    CancelCheck cancel_check, void* cancel_context) {
    plan = {};
    if (source_root_id.empty() || destination_root_id.empty() ||
        limits.maximum_depth == 0 || limits.maximum_entries == 0 ||
        limits.maximum_file_jobs == 0)
        return Status::failure(ErrorCode::InvalidArgument, "Roots and nonzero limits are required");
    if (!destination_root_writable)
        return Status::failure(ErrorCode::PermissionDenied, "Destination storage is not writable");
    if (!source_directory.empty()) {
        Status valid = validate_relative_path(source_directory);
        if (!valid.ok()) return valid;
    }
    if (!destination_directory.empty()) {
        Status valid = validate_relative_path(destination_directory);
        if (!valid.ok()) return valid;
    }
    std::vector<FileEntry> source_root_entries;
    Status status = source_provider.list_directory(source_root_id, source_directory,
                                                   source_root_entries);
    if (!status.ok()) return status;
    std::vector<FileEntry> destination_root_entries;
    status = destination_provider.list_directory(destination_root_id,
                                                  destination_directory,
                                                  destination_root_entries);
    if (!status.ok()) return status;
    std::vector<PendingDirectory> pending{{source_directory, destination_directory, 0, true}};
    std::set<std::string> visited, planned_directories, reserved_file_paths;
    std::size_t entry_count = 0;
    while (!pending.empty()) {
        if (cancel_check && cancel_check(cancel_context))
            return Status::failure(ErrorCode::Cancelled, "Directory copy planning cancelled");
        PendingDirectory current = std::move(pending.back());
        pending.pop_back();
        if (!visited.insert(current.source_path).second)
            return Status::failure(ErrorCode::ProtocolError, "Repeated source directory path");
        std::vector<FileEntry> entries;
        if (current.depth == 0) entries = source_root_entries;
        else {
            status = source_provider.list_directory(source_root_id, current.source_path, entries);
            if (!status.ok()) return status;
        }
        std::vector<FileEntry> destination_entries;
        if (current.destination_exists) {
            status = destination_provider.list_directory(destination_root_id,
                                                         current.destination_path,
                                                         destination_entries);
            if (!status.ok()) return status;
        }
        for (const auto& entry : entries) {
            if (++entry_count > limits.maximum_entries)
                return Status::failure(ErrorCode::InvalidArgument, "Directory entry limit exceeded");
            if (cancel_check && cancel_check(cancel_context))
                return Status::failure(ErrorCode::Cancelled, "Directory copy planning cancelled");
            if (entry.name.empty() || entry.name == "." || entry.name == ".." ||
                entry.name.find('/') != std::string::npos ||
                !validate_relative_path(entry.name).ok()) {
                ++plan.skipped_entries;
                plan.skip_reasons.push_back("Skipped unsafe entry name");
                continue;
            }
            const std::string source_path = join_path(current.source_path, entry.name);
            if (entry.path != source_path || !validate_relative_path(source_path).ok())
                return Status::failure(ErrorCode::ProtocolError,
                                       "Entry path does not match its parent/name");
            const std::string target_path = join_path(current.destination_path, entry.name);
            if (!validate_relative_path(target_path).ok())
                return Status::failure(ErrorCode::InvalidArgument, "Destination path invalid");
            const FileEntry* existing = find_entry(destination_entries, entry.name);
            if (entry.kind == EntryKind::Directory) {
                if (existing && existing->kind != EntryKind::Directory)
                    return Status::failure(ErrorCode::IoError,
                                           "A non-directory blocks destination folder: " + target_path);
                const bool target_exists = existing && existing->kind == EntryKind::Directory;
                if (!target_exists && planned_directories.insert(target_path).second)
                    plan.destination_directories.push_back(target_path);
                if (current.depth + 1 > limits.maximum_depth)
                    return Status::failure(ErrorCode::InvalidArgument, "Directory depth limit exceeded");
                pending.push_back({source_path, target_path, current.depth + 1, target_exists});
                continue;
            }
            if (entry.kind != EntryKind::File || !entry.readable || !entry.size_known) {
                ++plan.skipped_entries;
                plan.skip_reasons.push_back(source_path + ": unsupported, unreadable, or unknown-size");
                continue;
            }
            if (plan.files.size() >= limits.maximum_file_jobs)
                return Status::failure(ErrorCode::InvalidArgument, "File-job limit exceeded");
            std::vector<std::string> existing_paths;
            for (const auto& item : destination_entries)
                existing_paths.push_back(join_path(current.destination_path, item.name));
            existing_paths.insert(existing_paths.end(), reserved_file_paths.begin(),
                                  reserved_file_paths.end());
            FileCopyPlan file_plan;
            status = plan_file_copy(entry, true, current.destination_path, existing_paths,
                                    CopyConflictPolicy::Rename, file_plan);
            if (!status.ok()) return status;
            if (!reserved_file_paths.insert(file_plan.destination_relative_path).second)
                return Status::failure(ErrorCode::ProtocolError, "Duplicate planned destination path");
            plan.files.push_back({source_path, entry, file_plan.destination_relative_path});
        }
    }
    std::sort(plan.destination_directories.begin(), plan.destination_directories.end(),
        [](const std::string& a, const std::string& b) {
            const auto depth = [](const std::string& p) {
                return static_cast<std::size_t>(std::count(p.begin(), p.end(), '/')) + 1;
            };
            const auto da = depth(a), db = depth(b);
            return da == db ? a < b : da < db;
        });
    std::sort(plan.files.begin(), plan.files.end(),
        [](const DirectoryCopyFile& a, const DirectoryCopyFile& b) {
            return a.source_relative_path < b.source_relative_path;
        });
    return Status::success();
}

Status make_directory_copy_task_context(
    const DirectoryCopyFile& file,
    FileSystemProvider& source_provider, const std::string& source_root_id,
    FileSystemProvider& destination_provider, const std::string& destination_root_id,
    bool destination_root_writable, FileCopyTaskContext& task) {
    task = {};
    if (source_root_id.empty() || destination_root_id.empty())
        return Status::failure(ErrorCode::InvalidArgument, "Copy roots are required");
    if (!destination_root_writable)
        return Status::failure(ErrorCode::PermissionDenied,
                               "Destination storage is not writable");
    Status valid = validate_relative_path(file.source_relative_path);
    if (!valid.ok()) return valid;
    valid = validate_relative_path(file.destination_relative_path);
    if (!valid.ok()) return valid;
    if (file.source_entry.path != file.source_relative_path)
        return Status::failure(ErrorCode::ProtocolError,
                               "Planned source path does not match its file metadata");
    if (file.source_entry.kind != EntryKind::File ||
        !file.source_entry.readable || !file.source_entry.size_known)
        return Status::failure(ErrorCode::InvalidArgument,
                               "Planned source must be a readable known-size file");
    const std::size_t slash = file.destination_relative_path.find_last_of('/');
    const std::string parent = slash == std::string::npos
        ? std::string{} : file.destination_relative_path.substr(0, slash);
    const std::string name = slash == std::string::npos
        ? file.destination_relative_path : file.destination_relative_path.substr(slash + 1);
    if (name.empty() || !validate_relative_path(name).ok() ||
        name.find('/') != std::string::npos)
        return Status::failure(ErrorCode::InvalidArgument,
                               "Planned destination basename is invalid");
    task.source_provider = &source_provider;
    task.source_root_id = source_root_id;
    task.source_relative_path = file.source_relative_path;
    task.source_entry = file.source_entry;
    task.source_entry.name = name;
    task.destination_provider = &destination_provider;
    task.destination_root_id = destination_root_id;
    task.destination_root_writable = destination_root_writable;
    task.destination_directory = parent;
    task.conflict_policy = CopyConflictPolicy::Rename;
    return Status::success();
}

Status execute_directory_copy_plan(
    FileSystemProvider& source_provider, const std::string& source_root_id,
    FileSystemProvider& destination_provider, const std::string& destination_root_id,
    const DirectoryCopyPlan& plan, DirectoryCopyExecutionResult& result,
    CancelCheck cancel_check, void* cancel_context,
    TransferProgress progress, void* progress_context) {
    result = {};
    if (source_root_id.empty() || destination_root_id.empty())
        return Status::failure(ErrorCode::InvalidArgument, "Copy roots are required");
    const auto fail = [&result](const std::string& path, Status status) {
        result.failed_path = path;
        result.partial = result.created_directories != 0 || result.completed_files != 0;
        return status;
    };
    for (const auto& directory : plan.destination_directories) {
        if (cancel_check && cancel_check(cancel_context))
            return fail(directory, Status::failure(ErrorCode::Cancelled,
                                                   "Directory copy cancelled before directory creation"));
        Status status = destination_provider.create_directory(destination_root_id, directory);
        if (!status.ok()) return fail(directory, status);
        ++result.created_directories;
    }
    for (const auto& file : plan.files) {
        if (cancel_check && cancel_check(cancel_context))
            return fail(file.destination_relative_path,
                        Status::failure(ErrorCode::Cancelled,
                                        "Directory copy cancelled before file transfer"));
        FileCopyTaskContext task;
        Status status = make_directory_copy_task_context(
            file, source_provider, source_root_id, destination_provider,
            destination_root_id, true, task);
        if (!status.ok()) return fail(file.destination_relative_path, status);
        status = execute_file_copy_task(&task, progress, progress_context,
                                         cancel_check, cancel_context);
        if (!status.ok()) return fail(file.destination_relative_path, status);
        if (task.result.skipped)
            return fail(file.destination_relative_path,
                        Status::failure(ErrorCode::IoError,
                                        "Planned file was unexpectedly skipped"));
        ++result.completed_files;
    }
    result.partial = false;
    return Status::success();
}

} // namespace mtp_explorer
