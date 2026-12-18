#include "mtp_explorer/transfer_queue_view.hpp"

namespace mtp_explorer {

Status TransferQueueView::dispatch(TransferQueueAction action) {
    refresh_selection();
    switch (action) {
    case TransferQueueAction::MoveUp:
        if (selected_index_ > 0) --selected_index_;
        return Status::success();
    case TransferQueueAction::MoveDown:
        if (selected_index_ + 1 < queue_.size()) ++selected_index_;
        return Status::success();
    case TransferQueueAction::StartNext: {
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
        return queue_.cancel(item->id);
    }
    }
    return Status::failure(ErrorCode::InvalidArgument,
                           "Unknown transfer queue action");
}

const TransferQueueItem* TransferQueueView::selected() const noexcept {
    if (queue_.size() == 0 || selected_index_ >= queue_.size()) return nullptr;
    return &queue_.items()[selected_index_];
}

void TransferQueueView::refresh_selection() noexcept {
    if (queue_.size() == 0) {
        selected_index_ = 0;
    } else if (selected_index_ >= queue_.size()) {
        selected_index_ = queue_.size() - 1;
    }
}

} // namespace mtp_explorer
