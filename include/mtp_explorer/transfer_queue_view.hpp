#pragma once

#include "mtp_explorer/transfer_queue.hpp"
#include "mtp_explorer/transfer_rate_meter.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mtp_explorer {

class TransferManager;

enum class TransferQueueAction {
    MoveUp,
    MoveDown,
    StartNext,
    CancelSelected
};

// A value snapshot suitable for rendering without retaining queue pointers.
struct TransferQueueRow {
    TransferId id{0};
    std::string display_name;
    std::string source;
    std::string destination;
    std::string error;
    TransferState state{TransferState::Pending};
    std::uint64_t transferred_bytes{0};
    std::uint64_t total_bytes{0};
    unsigned int progress_percent{0};
    std::uint64_t bytes_per_second{0};
    std::uint64_t estimated_remaining_seconds{0};
    bool eta_available{false};
    bool active{false};
    bool selected{false};
};

// Controller-facing model. It contains no console button IDs or rendering API.
// The manager-backed run_next() is synchronous: invoke it from a worker thread,
// not directly from a UI/render thread.
class TransferQueueView {
public:
    explicit TransferQueueView(TransferQueue& queue) noexcept : queue_(queue) {}
    explicit TransferQueueView(TransferManager& manager) noexcept;

    Status dispatch(TransferQueueAction action);
    Status run_next(TransferId& id);
    const TransferQueueItem* selected() const noexcept;
    std::size_t selected_index() const noexcept { return selected_index_; }
    std::size_t item_count() const noexcept { return queue_.size(); }
    std::vector<TransferQueueRow> snapshot() const;
    void refresh_selection() noexcept;

private:
    TransferQueue& queue_;
    TransferManager* manager_{nullptr};
    std::size_t selected_index_{0};
};

} // namespace mtp_explorer
