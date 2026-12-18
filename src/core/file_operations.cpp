#include "mtp_explorer/file_operations.hpp"

#include "mtp_explorer/safe_path.hpp"

#include <algorithm>
#include <string>

namespace mtp_explorer {
namespace {

bool contains_path(const std::vector<std::string>& paths,
                   const std::string& candidate) {
    return std::find(paths.begin(), paths.end(), candidate) != paths.end();
}

std::string base_name(const std::string& path) {
    const auto slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string renamed_name(const std::string& name, unsigned int index) {
    const auto dot = name.find_last_of('.');
    const bool has_extension = dot != std::string::npos && dot != 0;
    const std::string stem = has_extension ? name.substr(0, dot) : name;
    const std::string extension = has_extension ? name.substr(dot) : std::string{};
    return stem + " (" + std::to_string(index) + ")" + extension;
}

} // namespace

Status plan_file_copy(const FileEntry& source,
                      bool destination_root_writable,
                      const std::string& destination_directory,
                      const std::vector<std::string>& existing_relative_paths,
                      CopyConflictPolicy conflict_policy,
                      FileCopyPlan& plan) {
    plan = {};
    switch (conflict_policy) {
    case CopyConflictPolicy::Skip:
    case CopyConflictPolicy::Rename:
    case CopyConflictPolicy::Replace:
        break;
    default:
        return Status::failure(ErrorCode::InvalidArgument,
                               "Unknown copy conflict policy");
    }
    if (!destination_root_writable) {
        return Status::failure(ErrorCode::PermissionDenied,
                               "Destination storage is not writable");
    }
    if (source.kind != EntryKind::File || !source.readable || !source.size_known) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Source must be a readable regular file with a known size");
    }
    if (!destination_directory.empty()) {
        const Status valid_directory = validate_relative_path(destination_directory);
        if (!valid_directory.ok()) return valid_directory;
    }
    const Status valid_name = validate_relative_path(source.name);
    if (!valid_name.ok() || source.name.find('/') != std::string::npos) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Source filename is not a safe path component");
    }

    const std::string candidate = destination_directory.empty()
        ? source.name : destination_directory + "/" + source.name;
    if (!contains_path(existing_relative_paths, candidate)) {
        plan.action = CopyPlanAction::Copy;
        plan.destination_relative_path = candidate;
        return Status::success();
    }

    switch (conflict_policy) {
    case CopyConflictPolicy::Skip:
        plan.action = CopyPlanAction::Skip;
        return Status::success();
    case CopyConflictPolicy::Replace:
        plan.action = CopyPlanAction::Copy;
        plan.destination_relative_path = candidate;
        plan.replace_existing = true;
        return Status::success();
    case CopyConflictPolicy::Rename:
        break;
    default:
        return Status::failure(ErrorCode::InvalidArgument,
                               "Unknown copy conflict policy");
    }

    const std::string name = base_name(source.name);
    for (unsigned int index = 1; index <= 9999; ++index) {
        const std::string renamed = renamed_name(name, index);
        const std::string path = destination_directory.empty()
            ? renamed : destination_directory + "/" + renamed;
        if (path.size() > 4096) {
            return Status::failure(ErrorCode::InvalidArgument,
                                   "Renamed destination path is too long");
        }
        if (!contains_path(existing_relative_paths, path)) {
            const Status valid = validate_relative_path(path);
            if (!valid.ok()) return valid;
            plan.action = CopyPlanAction::Copy;
            plan.destination_relative_path = path;
            return Status::success();
        }
    }
    return Status::failure(ErrorCode::IoError,
                           "Could not find an unused destination filename");
}

} // namespace mtp_explorer
