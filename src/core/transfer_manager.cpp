#include "mtp_explorer/transfer_manager.hpp"

#include <algorithm>
#include <utility>

namespace mtp_explorer {

TransferManager::TransferManager(TransferClock clock, void* clock_context) noexcept
    : clock_(clock), clock_context_(clock_context) {}

Status TransferManager::enqueue(const std::string& source,
                                const std::string& destination,
                                std::uint64_t total_bytes,
                                TransferOperation operation,
                                void* operation_context, TransferId& id,
                                CancelCheck external_cancel,
                                void* external_cancel_context) {
    id = 0;
    if (!operation || !clock_) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer operation and monotonic clock are required");
    }

    Status status = coordinator_.enqueue(source, destination, total_bytes, id);
    if (!status.ok()) return status;

    std::shared_ptr<Task> task(new Task);
    task->id = id;
    task->operation = operation;
    task->operation_context = operation_context;
    task->external_cancel = external_cancel;
    task->external_cancel_context = external_cancel_context;
    tasks_.push_back(task);
    return Status::success();
}

Status TransferManager::run_next(TransferId& id) {
    id = 0;
    if (!clock_) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer manager has no monotonic clock");
    }

    Status status;
    std::shared_ptr<Task> task;
    {
        // Keep cancel() from mistaking a just-starting active job for a
        // pending job. Publish the active task before releasing this lock.
        std::lock_guard<std::mutex> lock(running_mutex_);
        status = coordinator_.start_next(clock_(clock_context_), id);
        if (!status.ok()) return status;

        task = find_task(id);
        if (!task) {
            const std::string reason = "Queued transfer has no execution handler";
            coordinator_.fail(id, reason);
            id = 0;
            return Status::failure(ErrorCode::InvalidArgument, reason);
        }

        task->state.store(Task::State::Running, std::memory_order_release);
        running_task_ = task;
    }
    ProgressContext progress{this, id, Status::success()};
    status = task->operation(task->operation_context, report_progress, &progress,
                             check_cancelled, task.get());

    if (status.ok() && !progress.error.ok()) {
        if (status.side_effect_committed) {
            status = Status::completed_with_warning(
                "Transfer was published, but progress reporting failed: " +
                progress.error.message);
        } else {
            status = progress.error;
        }
    }
    // Atomically close the cancellation window before finalizing the job.
    // A concurrent cancel either wins while the task is Running, or observes
    // Finishing and is rejected; it cannot report success after completion.
    Task::State expected = Task::State::Running;
    const bool entered_finishing = task->state.compare_exchange_strong(
        expected, Task::State::Finishing, std::memory_order_acq_rel);
    const bool cancellation_won = !entered_finishing &&
        expected == Task::State::CancelRequested;
    if (cancellation_won) {
        task->state.store(Task::State::Finishing, std::memory_order_release);
    }
    // Honor late cancellation only while no externally visible effect has
    // been committed. Once published, reporting Cancelled could trigger an
    // unsafe retry that overwrites or duplicates the completed destination.
    const bool cancellation_requested = cancellation_won || check_cancelled(task.get());
    if (status.ok() && cancellation_requested && !status.side_effect_committed) {
        status = Status::failure(ErrorCode::Cancelled, "Transfer cancelled");
    } else if (status.ok() && cancellation_requested &&
               status.side_effect_committed &&
               status.code == ErrorCode::None) {
        status = Status::completed_with_warning(
            "Transfer was published before the cancellation request could take effect");
    }

    if (status.code == ErrorCode::Cancelled) {
        const Status cancelled = coordinator_.cancel(id);
        if (!cancelled.ok()) status = cancelled;
    } else if (!status.ok()) {
        const std::string reason = status.message.empty()
            ? "Transfer operation failed" : status.message;
        const Status failed = coordinator_.fail(id, reason);
        if (!failed.ok()) status = failed;
    } else {
        const Status completed = coordinator_.complete(id);
        if (!completed.ok()) {
            coordinator_.fail(id, completed.message.empty()
                ? "Transfer ended before all bytes were reported"
                : completed.message);
            status = completed;
        }
    }

    task->state.store(Task::State::Finished, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(running_mutex_);
        erase_task(id);
        running_task_.reset();
    }
    return status;
}

Status TransferManager::cancel(TransferId id) {
    std::lock_guard<std::mutex> lock(running_mutex_);
    const std::shared_ptr<Task> active = running_task_;
    if (active && active->id == id) {
        Task::State expected = Task::State::Running;
        if (active->state.compare_exchange_strong(
                expected, Task::State::CancelRequested,
                std::memory_order_acq_rel)) {
            return Status::success();
        }
        if (expected == Task::State::CancelRequested) return Status::success();
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer is already finishing and can no longer be cancelled");
    }

    std::shared_ptr<Task> task = find_task(id);
    if (!task) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer task does not exist or is already finished");
    }

    // Holding the same lock prevents run_next() from promoting this pending
    // task between the active-task check and the queue cancellation.
    Status status = coordinator_.cancel(id);
    if (status.ok()) erase_task(id);
    return status;
}

void TransferManager::report_progress(void* opaque, std::uint64_t transferred,
                                      std::uint64_t total) {
    auto& context = *static_cast<ProgressContext*>(opaque);
    if (!context.error.ok()) return;

    const TransferQueueItem* item = context.manager->queue().find(context.id);
    if (!item || total != item->job.total_bytes()) {
        context.error = Status::failure(ErrorCode::InvalidArgument,
                                        "Transfer progress total changed unexpectedly");
        return;
    }

    context.error = context.manager->coordinator_.report_progress(
        context.id, transferred,
        context.manager->clock_(context.manager->clock_context_));
}

bool TransferManager::check_cancelled(void* opaque) {
    auto& task = *static_cast<Task*>(opaque);
    return task.state.load(std::memory_order_acquire) == Task::State::CancelRequested ||
           (task.external_cancel &&
            task.external_cancel(task.external_cancel_context));
}

std::shared_ptr<TransferManager::Task> TransferManager::find_task(TransferId id) noexcept {
    for (const auto& task : tasks_) {
        if (task && task->id == id) return task;
    }
    return {};
}

void TransferManager::erase_task(TransferId id) {
    tasks_.erase(std::remove_if(tasks_.begin(), tasks_.end(),
        [id](const std::shared_ptr<Task>& task) {
            return task && task->id == id;
        }), tasks_.end());
}

} // namespace mtp_explorer
