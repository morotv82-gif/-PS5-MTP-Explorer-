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
// Stable task context for TransferManager. All referenced providers must outlive
// the queued operation. Resolve Skip conflicts before enqueueing a transfer.
struct FileCopyTaskContext {
    FileSystemProvider* source_provider{nullptr};
    std::string source_root_id;
    std::string source_relative_path;
    FileEntry source_entry;
    FileSystemProvider* destination_provider{nullptr};
    std::string destination_root_id;
    bool destination_root_writable{false};
    std::string destination_directory;
    std::vector<std::string> existing_relative_paths;
    CopyConflictPolicy conflict_policy{CopyConflictPolicy::Skip};
    FileCopyResult result;
};

// Signature-compatible with TransferOperation.
Status execute_file_copy_task(void* context, TransferProgress progress,
                              void* progress_context, CancelCheck is_cancelled,
                              void* cancel_context);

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
