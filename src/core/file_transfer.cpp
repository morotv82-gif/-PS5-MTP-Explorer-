#include "mtp_explorer/file_transfer.hpp"

#include "mtp_explorer/safe_path.hpp"

#include <array>
#include <limits>

namespace mtp_explorer {

Status copy_stream(FileReader& source, AtomicFileWriter& destination,
                   const std::string& relative_path,
                   std::uint64_t expected_size, bool replace_existing,
                   CancelCheck cancel_check, void* cancel_context,
                   TransferProgress progress, void* progress_context) {
    const auto path_status = validate_relative_path(relative_path);
    if (!path_status.ok()) return path_status;

    destination.set_transfer_callbacks(cancel_check, cancel_context, progress, progress_context);
    const bool commit_progress = destination.reports_commit_progress();
    auto status = destination.begin(relative_path, expected_size, replace_existing);
    if (!status.ok()) return status;
    if (commit_progress && progress) progress(progress_context, 0, expected_size);

    const auto abort_with = [&destination](Status failure) {
        destination.abort();
        return failure;
    };

    std::array<std::uint8_t, 16 * 1024> buffer{};
    std::uint64_t transferred = 0;
    while (transferred < expected_size) {
        if (cancel_check && cancel_check(cancel_context)) {
            return abort_with(Status::failure(ErrorCode::Cancelled, "Transfer cancelled"));
        }

        const auto remaining = expected_size - transferred;
        const auto wanted = static_cast<std::size_t>(
            remaining < buffer.size() ? remaining : buffer.size());
        std::size_t received = 0;
        status = source.read(buffer.data(), wanted, received);
        if (!status.ok()) return abort_with(status);
        if (received == 0 || received > wanted) {
            return abort_with(Status::failure(ErrorCode::IoError, "Source ended early or returned an invalid read size"));
        }

        std::size_t offset = 0;
        while (offset < received) {
            if (cancel_check && cancel_check(cancel_context)) {
                return abort_with(Status::failure(ErrorCode::Cancelled, "Transfer cancelled"));
            }
            std::size_t written = 0;
            status = destination.write(buffer.data() + offset, received - offset, written);
            if (!status.ok()) return abort_with(status);
            if (written == 0 || written > received - offset) {
                return abort_with(Status::failure(ErrorCode::IoError, "Destination returned an invalid write size"));
            }
            offset += written;
            transferred += written;
            if (progress && !commit_progress) progress(progress_context, transferred, expected_size);
        }
    }

    // Honor cancellation even when the final data chunk has just been written.
    // Do not publish a completed temporary file after the user requested cancel.
    if (cancel_check && cancel_check(cancel_context)) {
        return abort_with(Status::failure(ErrorCode::Cancelled, "Transfer cancelled"));
    }

    // Detect a source whose advertised size was smaller than its actual data.
    std::uint8_t extra = 0;
    std::size_t extra_count = 0;
    status = source.read(&extra, 1, extra_count);
    if (!status.ok()) return abort_with(status);
    if (extra_count != 0) {
        return abort_with(Status::failure(ErrorCode::IoError, "Source contains more data than its advertised size"));
    }

    // A cancellation may arrive while checking EOF; check again before publish.
    if (cancel_check && cancel_check(cancel_context)) {
        return abort_with(Status::failure(ErrorCode::Cancelled, "Transfer cancelled"));
    }

    status = destination.commit();
    if (!status.ok()) return abort_with(status);
    // From this point onward the destination has been published. Preserve
    // that fact so a concurrent late cancellation cannot mark it uncommitted.
    status.side_effect_committed = true;
    return status;
}

} // namespace mtp_explorer
