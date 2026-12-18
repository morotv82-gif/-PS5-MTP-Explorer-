#pragma once

#include "mtp_explorer/file_operations.hpp"
#include "mtp_explorer/filesystem_provider.hpp"

namespace mtp_explorer {

struct FileCopyResult {
    bool skipped{false};
    std::string destination_relative_path;
};

// Copies one selected file between provider roots using bounded streaming and
// the destination provider's atomic writer. The caller supplies the already
// enumerated destination root's writable flag and existing relative paths.
Status copy_file_between_roots(
    FileSystemProvider& source_provider,
    const std::string& source_root_id,
    const std::string& source_relative_path,
    const FileEntry& source_entry,
    FileSystemProvider& destination_provider,
    const std::string& destination_root_id,
    bool destination_root_writable,
    const std::string& destination_directory,
    const std::vector<std::string>& existing_relative_paths,
    CopyConflictPolicy conflict_policy,
    FileCopyResult& result,
    CancelCheck cancel_check = nullptr,
    void* cancel_context = nullptr,
    TransferProgress progress = nullptr,
    void* progress_context = nullptr);

} // namespace mtp_explorer
