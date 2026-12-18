#include "mtp_explorer/transfer_coordinator.hpp"

namespace mtp_explorer {

Status TransferCoordinator::enqueue(const std::string& source,
                                    const std::string& destination,
                                    std::uint64_t total_bytes, TransferId& id) {
    return queue_.enqueue(source, destination, total_bytes, id);
}

Status TransferCoordinator::start_next(std::uint64_t monotonic_ms,
                                        TransferId& id) {
    id = 0;
    TransferId started = 0;
    Status status = queue_.start_next(started);
    if (!status.ok()) return status;

    const TransferQueueItem* item = queue_.find(started);
    if (!item) {
        queue_.fail_active(started, "Internal queue lookup failed");
        return Status::failure(ErrorCode::IoError,
                               "Started transfer could not be found");
    }

    status = rate_meter_.start(item->job.total_bytes(), monotonic_ms);
    if (!status.ok()) {
        queue_.fail_active(started, "Transfer rate meter failed to start");
        return status;
    }
    measured_id_ = started;
    id = started;
    return Status::success();
}

Status TransferCoordinator::report_progress(TransferId id,
                                             std::uint64_t transferred_bytes,
                                             std::uint64_t monotonic_ms) {
    if (id == 0 || id != measured_id_ || id != queue_.active_id()) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Progress does not belong to the measured active transfer");
    }
    Status status = rate_meter_.update(transferred_bytes, monotonic_ms);
    if (!status.ok()) return status;
    return queue_.update_active_progress(id, transferred_bytes);
}

Status TransferCoordinator::complete(TransferId id) {
    Status status = queue_.complete_active(id);
    if (!status.ok()) return status;
    measured_id_ = 0;
    return Status::success();
}

Status TransferCoordinator::fail(TransferId id, const std::string& reason) {
    Status status = queue_.fail_active(id, reason);
    if (!status.ok()) return status;
    measured_id_ = 0;
    return Status::success();
}

Status TransferCoordinator::cancel(TransferId id) {
    Status status = queue_.cancel(id);
    if (!status.ok()) return status;
    if (measured_id_ == id) measured_id_ = 0;
    return Status::success();
}

TransferRateSnapshot TransferCoordinator::active_rate() const noexcept {
    if (measured_id_ == 0 || measured_id_ != queue_.active_id()) return {};
    return rate_meter_.snapshot();
}

} // namespace mtp_explorer
