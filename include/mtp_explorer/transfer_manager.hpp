#pragma once

#include "mtp_explorer/file_transfer.hpp"
#include "mtp_explorer/transfer_coordinator.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace mtp_explorer {

using TransferClock = std::uint64_t (*)(void* context);

// Executes queued provider-specific operations serially while keeping queue,
// progress, rate/ETA, and cancellation state in one place. The operation and
// its context must remain valid until the job finishes or is cancelled pending.
using TransferOperation = Status (*)(void* operation_context,
                                     TransferProgress progress,
                                     void* progress_context,
                                     CancelCheck is_cancelled,
                                     void* cancel_context);

class TransferManager {
public:
    explicit TransferManager(TransferClock clock, void* clock_context = nullptr) noexcept;

    Status enqueue(const std::string& source, const std::string& destination,
                   std::uint64_t total_bytes, TransferOperation operation,
                   void* operation_context, TransferId& id,
                   CancelCheck external_cancel = nullptr,
                   void* external_cancel_context = nullptr);

    // Runs one queued operation synchronously. The executor may poll the
    // supplied cancellation callback between I/O chunks.
    Status run_next(TransferId& id);

    // Pending jobs are cancelled immediately. Active jobs receive an atomic
    // cancellation request and remain active until their executor unwinds.
    // Enqueue, run_next, pending cancellation, and queue inspection belong to
    // one owner thread; only active cancel requests may be made concurrently.
    Status cancel(TransferId id);

    const TransferCoordinator& coordinator() const noexcept { return coordinator_; }
    const TransferQueue& queue() const noexcept { return coordinator_.queue(); }
    TransferQueue& queue() noexcept { return coordinator_.queue(); }
    TransferRateSnapshot active_rate() const noexcept { return coordinator_.active_rate(); }
    TransferId active_id() const noexcept { return coordinator_.queue().active_id(); }

private:
    struct Task {
        enum class State : std::uint8_t {
            Queued,
            Running,
            CancelRequested,
            Finishing,
            Finished
        };

        TransferId id{0};
        TransferOperation operation{nullptr};
        void* operation_context{nullptr};
        CancelCheck external_cancel{nullptr};
        void* external_cancel_context{nullptr};
        std::atomic<State> state{State::Queued};
    };

    struct ProgressContext {
        TransferManager* manager{nullptr};
        TransferId id{0};
        Status error{};
    };

    static void report_progress(void* context, std::uint64_t transferred,
                                std::uint64_t total);
    static bool check_cancelled(void* context);
    std::shared_ptr<Task> find_task(TransferId id) noexcept;
    void erase_task(TransferId id);

    TransferClock clock_{nullptr};
    void* clock_context_{nullptr};
    TransferCoordinator coordinator_;
    std::vector<std::shared_ptr<Task>> tasks_;
    // Serializes publication/removal of the active task with concurrent cancel().
    // The operation itself runs without this lock so cancellation stays responsive.
    std::mutex running_mutex_;
    std::shared_ptr<Task> running_task_;
};

} // namespace mtp_explorer
