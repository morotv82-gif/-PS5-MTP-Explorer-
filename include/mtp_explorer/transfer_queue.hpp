#pragma once

#include "mtp_explorer/transfer_job.hpp"
#include "mtp_explorer/result.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>
#include <utility>

namespace mtp_explorer {

using TransferId = std::uint64_t;

struct TransferQueueItem {
    TransferId id{0};
    TransferJob job;

    TransferQueueItem(TransferId item_id, TransferJob transfer_job)
        : id(item_id), job(std::move(transfer_job)) {}
};

// Provider-neutral FIFO queue. It tracks one active job at a time; the caller
// remains responsible for performing I/O and signalling cancellation to it.
// Returned item pointers are short-lived and may be invalidated by enqueue().
class TransferQueue {
public:
    Status enqueue(const std::string& source, const std::string& destination,
                   std::uint64_t total_bytes, TransferId& id);

    Status start_next(TransferId& id);
    Status update_active_progress(TransferId id, std::uint64_t transferred_bytes);
    Status complete_active(TransferId id);
    Status fail_active(TransferId id, const std::string& reason);
    Status cancel(TransferId id);

    const TransferQueueItem* find(TransferId id) const noexcept;
    const std::vector<TransferQueueItem>& items() const noexcept { return items_; }
    TransferId active_id() const noexcept { return active_id_; }
    std::size_t pending_count() const noexcept;
    std::size_t size() const noexcept { return items_.size(); }

private:
    TransferQueueItem* find_mutable(TransferId id) noexcept;
    Status require_active(TransferId id, TransferQueueItem*& item);

    std::vector<TransferQueueItem> items_;
    TransferId next_id_{1};
    TransferId active_id_{0};
};

} // namespace mtp_explorer
