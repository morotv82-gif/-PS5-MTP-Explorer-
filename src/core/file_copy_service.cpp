#include "mtp_explorer/file_copy_service.hpp"

#include "mtp_explorer/safe_path.hpp"

#include <memory>

namespace mtp_explorer {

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
