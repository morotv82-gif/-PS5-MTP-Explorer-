#pragma once

#include "mtp_explorer/file_entry.hpp"
#include "mtp_explorer/result.hpp"

#include <string>
#include <vector>

namespace mtp_explorer {

enum class CopyConflictPolicy {
    Skip,
    Rename,
    Replace
};

enum class CopyPlanAction {
    Copy,
    Skip
};

struct FileCopyPlan {
    CopyPlanAction action{CopyPlanAction::Skip};
    std::string destination_relative_path;
    bool replace_existing{false};
};

// Plans one regular-file copy into a writable destination directory.
// Existing paths are relative to the destination root. This function does not
// perform I/O; the platform writer must still enforce root confinement and
// atomically implement replace_existing.
Status plan_file_copy(const FileEntry& source,
                      bool destination_root_writable,
                      const std::string& destination_directory,
                      const std::vector<std::string>& existing_relative_paths,
                      CopyConflictPolicy conflict_policy,
                      FileCopyPlan& plan);

} // namespace mtp_explorer
