#include "mtp_explorer/transfer_queue_view.hpp"

#include "mtp_explorer/transfer_manager.hpp"

namespace mtp_explorer {
namespace {

std::string file_name_from_path(const std::string& path) {
    const std::size_t separator = path.find_last_of("/\\");
    if (separator == std::string::npos) return path;
    if (separator + 1 >= path.size()) return path;
    return path.substr(separator + 1);
}

} // namespace

TransferQueueView::TransferQueueView(TransferManager& manager) noexcept
    : queue_(const_cast<TransferQueue&>(manager.queue())), manager_(&manager) {}

Status TransferQueueView::dispatch(TransferQueueAction action) {
    refresh_selection();
    switch (action) {
    case TransferQueueAction::MoveUp:
        if (selected_index_ > 0) --selected_index_;
        return Status::success();
    case TransferQueueAction::MoveDown:
        if (selected_index_ + 1 < queue_.size()) ++selected_index_;
        return Status::success();
    case TransferQueueAction::StartNext:
        if (manager_) {
            return Status::failure(ErrorCode::InvalidArgument,
                "Run manager-backed transfers on a worker thread using run_next()");
        } else {
            TransferId started = 0;
            Status status = queue_.start_next(started);
            if (!status.ok()) return status;
            for (std::size_t i = 0; i < queue_.size(); ++i) {
                if (queue_.items()[i].id == started) {
                    selected_index_ = i;
                    break;
                }
            }
            return Status::success();
        }
    case TransferQueueAction::CancelSelected: {
        const TransferQueueItem* item = selected();
        if (!item) {
            return Status::failure(ErrorCode::InvalidArgument,
                                   "No transfer is selected");
        }
        return manager_ ? manager_->cancel(item->id) : queue_.cancel(item->id);
    }
    }
    return Status::failure(ErrorCode::InvalidArgument,
                           "Unknown transfer queue action");
}

Status TransferQueueView::run_next(TransferId& id) {
    if (!manager_) {
        id = 0;
        return Status::failure(ErrorCode::InvalidArgument,
                               "This view is not connected to a transfer manager");
    }
    const Status status = manager_->run_next(id);
    if (status.ok()) {
        for (std::size_t i = 0; i < queue_.size(); ++i) {
            if (queue_.items()[i].id == id) {
                selected_index_ = i;
                break;
            }
        }
    }
    refresh_selection();
    return status;
}

const TransferQueueItem* TransferQueueView::selected() const noexcept {
    if (queue_.size() == 0 || selected_index_ >= queue_.size()) return nullptr;
    return &queue_.items()[selected_index_];
}

std::vector<TransferQueueRow> TransferQueueView::snapshot() const {
    std::vector<TransferQueueRow> rows;
    rows.reserve(queue_.size());
    const TransferId active_id = manager_ ? manager_->active_id() : queue_.active_id();
    const TransferRateSnapshot rate = manager_ ? manager_->active_rate()
                                                : TransferRateSnapshot{};

    for (std::size_t i = 0; i < queue_.size(); ++i) {
        const TransferQueueItem& item = queue_.items()[i];
        const TransferJob& job = item.job;
        TransferQueueRow row;
        row.id = item.id;
        row.source = job.source();
        row.destination = job.destination();
        row.display_name = file_name_from_path(row.destination);
        row.error = job.error();
        row.state = job.state();
        row.transferred_bytes = job.transferred_bytes();
        row.total_bytes = job.total_bytes();
        row.progress_percent = job.progress_percent();
        row.active = item.id == active_id && active_id != 0;
        row.selected = i == selected_index_;
        if (row.active && manager_) {
            row.bytes_per_second = rate.average_bytes_per_second;
            row.estimated_remaining_seconds = rate.estimated_remaining_seconds;
            row.eta_available = rate.eta_available;
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

void TransferQueueView::refresh_selection() noexcept {
    if (queue_.size() == 0) {
        selected_index_ = 0;
    } else if (selected_index_ >= queue_.size()) {
        selected_index_ = queue_.size() - 1;
    }
}

} // namespace mtp_explorer
