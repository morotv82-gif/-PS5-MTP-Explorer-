#pragma once

#include "mtp_explorer/transfer_queue.hpp"

#include <cstddef>

namespace mtp_explorer {

enum class TransferQueueAction {
    MoveUp,
    MoveDown,
    StartNext,
    CancelSelected
};

// Small controller-facing model. It deliberately contains no PS5 button IDs
// or rendering API so the eventual console UI can bind its own controls.
class TransferQueueView {
public:
    explicit TransferQueueView(TransferQueue& queue) noexcept : queue_(queue) {}

    Status dispatch(TransferQueueAction action);
    const TransferQueueItem* selected() const noexcept;
    std::size_t selected_index() const noexcept { return selected_index_; }
    std::size_t item_count() const noexcept { return queue_.size(); }
    void refresh_selection() noexcept;

private:
    TransferQueue& queue_;
    std::size_t selected_index_{0};
};

} // namespace mtp_explorer
