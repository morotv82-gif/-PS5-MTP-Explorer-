#include "mtp_explorer/mtp_file_transfer.hpp"
#include "mtp_explorer/safe_path.hpp"

#include <limits>

namespace mtp_explorer {
namespace {

struct DownloadContext {
    AtomicFileWriter* writer;
    CancelCheck cancel;
    void* cancel_context;
    TransferProgress progress;
    void* progress_context;
    std::uint64_t transferred{0};
    std::uint64_t total{0};
};

Status mtp_to_writer(void* opaque, const std::uint8_t* data, std::size_t size) {
    auto& ctx = *static_cast<DownloadContext*>(opaque);
    if (size > ctx.total - ctx.transferred)
        return Status::failure(ErrorCode::IoError, "MTP object exceeds expected metadata size");
    std::size_t offset = 0;
    while (offset < size) {
        if (ctx.cancel && ctx.cancel(ctx.cancel_context))
            return Status::failure(ErrorCode::Cancelled, "Download cancelled");
        std::size_t written = 0;
        Status s = ctx.writer->write(data + offset, size - offset, written);
        if (!s.ok()) return s;
        if (written == 0 || written > size - offset)
            return Status::failure(ErrorCode::IoError, "Destination returned invalid write progress");
        offset += written;
        ctx.transferred += written;
        if (ctx.progress) ctx.progress(ctx.progress_context, ctx.transferred, ctx.total);
    }
    return Status::success();
}

struct UploadContext {
    FileReader* reader;
    CancelCheck cancel;
    void* cancel_context;
    TransferProgress progress;
    void* progress_context;
    std::uint64_t transferred{0};
    std::uint64_t total{0};
};

Status mtp_from_reader(void* opaque, std::uint8_t* buffer,
                       std::size_t capacity, std::size_t& produced) {
    auto& ctx = *static_cast<UploadContext*>(opaque);
    produced = 0;
    if (ctx.cancel && ctx.cancel(ctx.cancel_context))
        return Status::failure(ErrorCode::Cancelled, "Upload cancelled");
    const auto remaining = ctx.total - ctx.transferred;
    if (remaining == 0)
        return Status::failure(ErrorCode::IoError, "Upload source requested beyond declared size");
    const auto wanted = static_cast<std::size_t>(
        remaining < capacity ? remaining : capacity);
    Status s = ctx.reader->read(buffer, wanted, produced);
    if (!s.ok()) return s;
    if (produced == 0 || produced > wanted)
        return Status::failure(ErrorCode::IoError, "Upload source ended early or returned invalid read size");
    ctx.transferred += produced;
    if (ctx.progress) ctx.progress(ctx.progress_context, ctx.transferred, ctx.total);
    return Status::success();
}

} // namespace

Status download_mtp_object(MtpSession& session, std::uint32_t object_handle,
                           AtomicFileWriter& destination,
                           const std::string& relative_path,
                           std::uint64_t expected_size,
                           bool replace_existing,
                           CancelCheck cancel_check, void* cancel_context,
                           TransferProgress progress, void* progress_context) {
    const Status path = validate_relative_path(relative_path);
    if (!path.ok()) return path;
    Status s = destination.begin(relative_path, expected_size, replace_existing);
    if (!s.ok()) return s;

    DownloadContext context{&destination, cancel_check, cancel_context,
                            progress, progress_context, 0, expected_size};
    s = session.get_object_stream(object_handle, mtp_to_writer, &context,
                                  cancel_check, cancel_context);
    if (!s.ok()) {
        destination.abort();
        return s;
    }
    if (context.transferred != expected_size) {
        destination.abort();
        return Status::failure(ErrorCode::IoError,
                               "Downloaded object size differs from expected metadata size");
    }
    s = destination.commit();
    if (!s.ok()) {
        destination.abort();
        return s;
    }
    s.side_effect_committed = true;
    return s;
}

Status upload_file_to_mtp(MtpSession& session, FileReader& source,
                          const MtpObjectInfoUpload& upload,
                          std::uint32_t& created_object_handle,
                          CancelCheck cancel_check, void* cancel_context,
                          TransferProgress progress, void* progress_context) {
    created_object_handle = 0;
    if (upload.size_bytes > std::numeric_limits<std::uint32_t>::max())
        return Status::failure(ErrorCode::InvalidArgument,
                               "Object size exceeds standard MTP 32-bit transfer limit");

    UploadContext context{&source, cancel_check, cancel_context,
                          progress, progress_context, 0, upload.size_bytes};
    Status s = session.upload_object(upload, mtp_from_reader, &context,
                                     created_object_handle,
                                     cancel_check, cancel_context);
    if (!s.ok()) {
        // SendObjectInfo may already have created a remote placeholder and
        // assigned its handle before SendObject failed. Preserve that handle
        // so recovery code can identify the partial object; do not imply the
        // remote side effect was rolled back.
        if (created_object_handle != 0) s.side_effect_committed = true;
        return s;
    }
    // SendObject has completed and the device returned an object handle. Keep
    // the publication fact even if local accounting detects a mismatch.
    s.side_effect_committed = true;
    if (context.transferred != upload.size_bytes) {
        return Status::completed_with_warning(
            "Remote object was created, but uploaded byte accounting differs from declared size");
    }

    // SendObject transmits exactly the declared byte count. Probe the local
    // reader once more so a source larger than its metadata cannot silently
    // produce a truncated remote object. The remote object is already
    // published, so report a committed warning rather than a retryable error.
    std::uint8_t extra = 0;
    std::size_t extra_count = 0;
    const Status eof_status = source.read(&extra, 1, extra_count);
    if (!eof_status.ok()) {
        return Status::completed_with_warning(
            "Remote object was created, but the local source could not be verified at EOF");
    }
    if (extra_count != 0) {
        return Status::completed_with_warning(
            "Remote object was created using the declared size, but the local source contains additional data");
    }
    return s;
}


Status execute_mtp_upload_task(void* opaque, TransferProgress progress,
                               void* progress_context, CancelCheck is_cancelled,
                               void* cancel_context) {
    if (!opaque)
        return Status::failure(ErrorCode::InvalidArgument, "MTP upload task context is missing");
    auto& task = *static_cast<MtpUploadTaskContext*>(opaque);
    task.created_object_handle = 0;
    if (!task.session || !task.source)
        return Status::failure(ErrorCode::InvalidArgument, "MTP upload task dependencies are missing");
    return upload_file_to_mtp(*task.session, *task.source, task.upload,
                              task.created_object_handle, is_cancelled,
                              cancel_context, progress, progress_context);
}

Status execute_mtp_download_task(void* opaque, TransferProgress progress,
                                 void* progress_context, CancelCheck is_cancelled,
                                 void* cancel_context) {
    if (!opaque)
        return Status::failure(ErrorCode::InvalidArgument, "MTP download task context is missing");
    auto& task = *static_cast<MtpDownloadTaskContext*>(opaque);
    if (!task.session || !task.destination)
        return Status::failure(ErrorCode::InvalidArgument, "MTP download task dependencies are missing");
    return download_mtp_object(*task.session, task.object_handle, *task.destination,
                               task.relative_path, task.expected_size,
                               task.replace_existing, is_cancelled, cancel_context,
                               progress, progress_context);
}

} // namespace mtp_explorer
