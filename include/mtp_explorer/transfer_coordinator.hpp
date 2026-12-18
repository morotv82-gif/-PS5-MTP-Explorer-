#pragma once

#include "mtp_explorer/transfer_queue.hpp"
#include "mtp_explorer/transfer_rate_meter.hpp"

namespace mtp_explorer {

// Coordinates queue state and the active transfer's speed/ETA measurements.
// Actual USB/file I/O remains in the platform transfer executor.
class TransferCoordinator {
public:
    Status enqueue(const std::string& source, const std::string& destination,
                   std::uint64_t total_bytes, TransferId& id);
    Status start_next(std::uint64_t monotonic_ms, TransferId& id);
    Status report_progress(TransferId id, std::uint64_t transferred_bytes,
                           std::uint64_t monotonic_ms);
    Status complete(TransferId id);
    Status fail(TransferId id, const std::string& reason);
    Status cancel(TransferId id);

    const TransferQueue& queue() const noexcept { return queue_; }
    TransferQueue& queue() noexcept { return queue_; }
    TransferRateSnapshot active_rate() const noexcept;
    TransferId measured_transfer_id() const noexcept { return measured_id_; }

private:
    TransferQueue queue_;
    TransferRateMeter rate_meter_;
    TransferId measured_id_{0};
};

} // namespace mtp_explorer
