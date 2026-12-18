#include "mtp_explorer/file_copy_service.hpp"

#include "mtp_explorer/safe_path.hpp"

#include <memory>

namespace mtp_explorer {

Status execute_file_copy_task(void* opaque, TransferProgress progress,
                              void* progress_context, CancelCheck is_cancelled,
                              void* cancel_context) {
    if (!opaque)
        return Status::failure(ErrorCode::InvalidArgument,
                               "File-copy task context is missing");
    auto& task = *static_cast<FileCopyTaskContext*>(opaque);
    if (!task.source_provider || !task.destination_provider)
        return Status::failure(ErrorCode::InvalidArgument,
                               "File-copy task providers are missing");
    if (task.conflict_policy == CopyConflictPolicy::Skip)
        return Status::failure(ErrorCode::InvalidArgument,
                               "Resolve skipped conflicts before enqueueing a transfer");
    return copy_file_between_roots(
        *task.source_provider, task.source_root_id, task.source_relative_path,
        task.source_entry, *task.destination_provider, task.destination_root_id,
        task.destination_root_writable, task.destination_directory,
        task.existing_relative_paths, task.conflict_policy, task.result,
        is_cancelled, cancel_context, progress, progress_context);
}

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
    CancelCheck cancel_check,
    void* cancel_context,
    TransferProgress progress,
    void* progress_context) {
    result = {};
    const Status source_path_status = validate_relative_path(source_relative_path);
    if (!source_path_status.ok()) return source_path_status;
    if (source_root_id.empty() || destination_root_id.empty()) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Source and destination roots are required");
    }
    if (source_entry.kind != EntryKind::File) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Only regular files can be copied");
    }
    if (!source_entry.readable) {
        return Status::failure(ErrorCode::PermissionDenied,
                               "The selected source file is not readable");
    }

    FileCopyPlan plan;
    Status status = plan_file_copy(source_entry, destination_root_writable,
                                   destination_directory,
                                   existing_relative_paths, conflict_policy,
                                   plan);
    if (!status.ok()) return status;
    if (plan.action == CopyPlanAction::Skip) {
        result.skipped = true;
        return Status::success();
    }
    // Prevent a same-provider, same-root copy from replacing its own source.
    if (&source_provider == &destination_provider &&
        source_root_id == destination_root_id &&
        source_relative_path == plan.destination_relative_path) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Source and destination refer to the same file");
    }

    std::unique_ptr<FileReader> reader;
    status = source_provider.open_read(source_root_id, source_relative_path,
                                       reader);
    if (!status.ok()) return status;
    if (!reader) {
        return Status::failure(ErrorCode::IoError,
                               "Source provider returned no file reader");
    }

    std::unique_ptr<AtomicFileWriter> writer;
    status = destination_provider.create_atomic_writer(destination_root_id,
                                                        writer);
    if (!status.ok()) return status;
    if (!writer) {
        return Status::failure(ErrorCode::IoError,
                               "Destination provider returned no atomic writer");
    }

    status = copy_stream(*reader, *writer, plan.destination_relative_path,
                         source_entry.size_bytes, plan.replace_existing,
                         cancel_check, cancel_context, progress,
                         progress_context);
    if (!status.ok()) return status;

    result.destination_relative_path = plan.destination_relative_path;
    return Status::success();
}

} // namespace mtp_explorer
