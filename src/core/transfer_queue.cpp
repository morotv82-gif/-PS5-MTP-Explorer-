#include "mtp_explorer/transfer_queue.hpp"

#include <limits>
#include <utility>

namespace mtp_explorer {

Status TransferQueue::enqueue(const std::string& source,
                              const std::string& destination,
                              std::uint64_t total_bytes, TransferId& id) {
    id = 0;
    if (source.empty() || destination.empty()) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer source and destination must not be empty");
    }
    if (next_id_ == 0 || next_id_ == std::numeric_limits<TransferId>::max()) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer ID space is exhausted");
    }

    const TransferId assigned_id = next_id_++;
    items_.emplace_back(assigned_id,
                        TransferJob(source, destination, total_bytes));
    id = assigned_id;
    return Status::success();
}

Status TransferQueue::start_next(TransferId& id) {
    id = 0;
    if (active_id_ != 0) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "A transfer is already active");
    }

    for (auto& item : items_) {
        if (item.job.state() == TransferState::Pending) {
            if (!item.job.start()) {
                return Status::failure(ErrorCode::InvalidArgument,
                                       "Pending transfer could not be started");
            }
            active_id_ = item.id;
            id = item.id;
            return Status::success();
        }
    }
    return Status::failure(ErrorCode::InvalidArgument,
                           "No pending transfers are queued");
}

Status TransferQueue::require_active(TransferId id, TransferQueueItem*& item) {
    item = nullptr;
    if (id == 0 || id != active_id_) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer ID is not the active job");
    }
    item = find_mutable(id);
    if (!item || item->job.state() != TransferState::Running) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Active transfer is not running");
    }
    return Status::success();
}

Status TransferQueue::update_active_progress(TransferId id,
                                            std::uint64_t transferred_bytes) {
    TransferQueueItem* item = nullptr;
    Status status = require_active(id, item);
    if (!status.ok()) return status;
    if (!item->job.update_progress(transferred_bytes)) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer progress is invalid or moved backwards");
    }
    return Status::success();
}

Status TransferQueue::complete_active(TransferId id) {
    TransferQueueItem* item = nullptr;
    Status status = require_active(id, item);
    if (!status.ok()) return status;
    if (!item->job.complete()) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer cannot complete before all bytes are sent");
    }
    active_id_ = 0;
    return Status::success();
}

Status TransferQueue::fail_active(TransferId id, const std::string& reason) {
    TransferQueueItem* item = nullptr;
    Status status = require_active(id, item);
    if (!status.ok()) return status;
    if (!item->job.fail(reason)) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer failure requires a non-empty reason");
    }
    active_id_ = 0;
    return Status::success();
}

Status TransferQueue::cancel(TransferId id) {
    TransferQueueItem* item = find_mutable(id);
    if (!item || !item->job.cancel()) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer does not exist or is already finished");
    }
    if (active_id_ == id) active_id_ = 0;
    return Status::success();
}

TransferQueueItem* TransferQueue::find_mutable(TransferId id) noexcept {
    for (auto& item : items_) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

const TransferQueueItem* TransferQueue::find(TransferId id) const noexcept {
    for (const auto& item : items_) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

std::size_t TransferQueue::pending_count() const noexcept {
    std::size_t count = 0;
    for (const auto& item : items_) {
        if (item.job.state() == TransferState::Pending) ++count;
    }
    return count;
}

} // namespace mtp_explorer
