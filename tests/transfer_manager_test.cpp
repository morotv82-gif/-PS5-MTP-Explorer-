#include "mtp_explorer/transfer_manager.hpp"

#include <atomic>
#include <cassert>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

using namespace mtp_explorer;

struct Clock {
    std::uint64_t now{1000};
};
static std::uint64_t tick(void* p) {
    auto& clock = *static_cast<Clock*>(p);
    return ++clock.now;
}

struct OperationContext {
    TransferManager* manager{nullptr};
    TransferId id{0};
    std::uint64_t bytes{0};
    std::uint64_t total{0};
    bool fail{false};
    bool request_cancel{false};
    bool saw_cancel{false};
    bool ignore_cancel_result{false};
};

static Status run_operation(void* opaque, TransferProgress progress,
                            void* progress_context, CancelCheck cancelled,
                            void* cancel_context) {
    auto& context = *static_cast<OperationContext*>(opaque);
    if (context.request_cancel) {
        assert(context.manager->cancel(context.id).ok());
        context.saw_cancel = cancelled(cancel_context);
        if (context.ignore_cancel_result) return Status::success();
        return context.saw_cancel
            ? Status::failure(ErrorCode::Cancelled, "Cancelled by test")
            : Status::failure(ErrorCode::IoError, "Cancellation was not observed");
    }

    progress(progress_context, context.bytes, context.total);
    if (context.fail)
        return Status::failure(ErrorCode::IoError, "Injected transfer failure");
    return Status::success();
}

static bool external_cancel_requested(void* opaque) {
    return static_cast<std::atomic<bool>*>(opaque)->load(std::memory_order_acquire);
}

struct ConcurrentOperationContext {
    std::mutex mutex;
    std::condition_variable condition;
    bool entered{false};
    bool release{false};
};

static Status wait_for_concurrent_cancel(void* opaque, TransferProgress,
                                         void*, CancelCheck, void*) {
    auto& context = *static_cast<ConcurrentOperationContext*>(opaque);
    std::unique_lock<std::mutex> lock(context.mutex);
    context.entered = true;
    context.condition.notify_all();
    context.condition.wait(lock, [&context] { return context.release; });
    // Deliberately return success: TransferManager must honor the cancellation
    // request that arrived while this operation was active.
    return Status::success();
}

int main() {
    Clock clock;
    TransferManager manager(tick, &clock);
    TransferId upload = 0, failed = 0, cancelled = 0, pending = 0;
    OperationContext upload_context{&manager, 0, 100, 100, false, false, false};
    assert(manager.enqueue("ps5:/a.bin", "mtp:/a.bin", 100, run_operation,
                           &upload_context, upload).ok());
    upload_context.id = upload;

    TransferId executed = 0;
    assert(manager.run_next(executed).ok());
    assert(executed == upload);
    assert(manager.queue().find(upload)->job.state() == TransferState::Completed);
    assert(manager.queue().find(upload)->job.transferred_bytes() == 100);
    assert(manager.active_id() == 0);

    OperationContext failure_context{&manager, 0, 20, 100, true, false, false};
    assert(manager.enqueue("ps5:/b.bin", "mtp:/b.bin", 100, run_operation,
                           &failure_context, failed).ok());
    failure_context.id = failed;
    const Status failure = manager.run_next(executed);
    assert(failure.code == ErrorCode::IoError);
    assert(manager.queue().find(failed)->job.state() == TransferState::Failed);
    assert(manager.queue().find(failed)->job.transferred_bytes() == 20);

    OperationContext cancel_context{&manager, 0, 0, 0, false, true, false};
    assert(manager.enqueue("ps5:/c.bin", "mtp:/c.bin", 0, run_operation,
                           &cancel_context, cancelled).ok());
    cancel_context.id = cancelled;
    const Status cancel_result = manager.run_next(executed);
    assert(cancel_result.code == ErrorCode::Cancelled);
    assert(cancel_context.saw_cancel);
    assert(manager.queue().find(cancelled)->job.state() == TransferState::Cancelled);

    // The manager must not report completion if an executor ignores a
    // cancellation request and incorrectly returns success.
    TransferId ignored_cancel = 0;
    OperationContext ignored_cancel_context{&manager, 0, 0, 0, false, true, false};
    ignored_cancel_context.ignore_cancel_result = true;
    assert(manager.enqueue("ps5:/ignored-cancel", "mtp:/ignored-cancel", 0,
                           run_operation, &ignored_cancel_context,
                           ignored_cancel).ok());
    ignored_cancel_context.id = ignored_cancel;
    const Status ignored_cancel_result = manager.run_next(executed);
    assert(ignored_cancel_result.code == ErrorCode::Cancelled);
    assert(ignored_cancel_context.saw_cancel);
    assert(manager.queue().find(ignored_cancel)->job.state() == TransferState::Cancelled);

    OperationContext pending_context{&manager, 0, 10, 10, false, false, false};
    assert(manager.enqueue("ps5:/d.bin", "mtp:/d.bin", 10, run_operation,
                           &pending_context, pending).ok());
    assert(manager.cancel(pending).ok());
    assert(manager.queue().find(pending)->job.state() == TransferState::Cancelled);
    assert(!manager.cancel(pending).ok());

    // A zero-byte task can complete without emitting a progress callback.
    OperationContext empty_context{&manager, 0, 0, 0, false, false, false};
    assert(manager.enqueue("ps5:/empty", "mtp:/empty", 0, run_operation,
                           &empty_context, upload).ok());
    assert(manager.run_next(executed).ok());
    assert(manager.queue().find(upload)->job.state() == TransferState::Completed);

    // A real concurrent cancellation must see the active task from the
    // moment run_next() promotes it, and must not race the final success.
    TransferId concurrent_id = 0;
    ConcurrentOperationContext concurrent_context;
    assert(manager.enqueue("ps5:/concurrent", "mtp:/concurrent", 0,
                           wait_for_concurrent_cancel, &concurrent_context,
                           concurrent_id).ok());
    Status concurrent_result = Status::success();
    TransferId concurrent_executed = 0;
    std::thread worker([&] {
        concurrent_result = manager.run_next(concurrent_executed);
    });
    {
        std::unique_lock<std::mutex> lock(concurrent_context.mutex);
        concurrent_context.condition.wait(lock, [&] {
            return concurrent_context.entered;
        });
    }
    assert(manager.cancel(concurrent_id).ok());
    {
        std::lock_guard<std::mutex> lock(concurrent_context.mutex);
        concurrent_context.release = true;
    }
    concurrent_context.condition.notify_all();
    worker.join();
    assert(concurrent_executed == concurrent_id);
    assert(concurrent_result.code == ErrorCode::Cancelled);
    assert(manager.queue().find(concurrent_id)->job.state() == TransferState::Cancelled);

    // A cancellation racing with the final publication must not turn an
    // already-committed destination into a Cancelled job.
    TransferId committed_id = 0;
    ConcurrentOperationContext committed_context;
    auto committed_operation = [](void* opaque, TransferProgress, void*,
                                  CancelCheck, void*) -> Status {
        auto& context = *static_cast<ConcurrentOperationContext*>(opaque);
        std::unique_lock<std::mutex> lock(context.mutex);
        context.entered = true;
        context.condition.notify_all();
        context.condition.wait(lock, [&context] { return context.release; });
        Status result = Status::success();
        result.side_effect_committed = true;
        return result;
    };
    assert(manager.enqueue("ps5:/committed", "mtp:/committed", 0,
                           committed_operation, &committed_context,
                           committed_id).ok());
    Status committed_result = Status::failure(ErrorCode::IoError, "not run");
    TransferId committed_executed = 0;
    std::thread committed_worker([&] {
        committed_result = manager.run_next(committed_executed);
    });
    {
        std::unique_lock<std::mutex> lock(committed_context.mutex);
        committed_context.condition.wait(lock, [&] {
            return committed_context.entered;
        });
    }
    assert(manager.cancel(committed_id).ok());
    {
        std::lock_guard<std::mutex> lock(committed_context.mutex);
        committed_context.release = true;
    }
    committed_context.condition.notify_all();
    committed_worker.join();
    assert(committed_executed == committed_id);
    assert(committed_result.ok());
    assert(committed_result.code == ErrorCode::CompletedWithWarning);
    assert(committed_result.side_effect_committed);
    assert(manager.queue().find(committed_id)->job.state() == TransferState::Completed);

    // The same rule applies to an external cancellation source that becomes
    // active after the operation has already published its destination.
    TransferId external_committed_id = 0;
    ConcurrentOperationContext external_context;
    std::atomic<bool> external_requested{false};
    assert(manager.enqueue("ps5:/external-committed", "mtp:/external-committed", 0,
                           committed_operation, &external_context,
                           external_committed_id, external_cancel_requested,
                           &external_requested).ok());
    Status external_result = Status::failure(ErrorCode::IoError, "not run");
    TransferId external_executed = 0;
    std::thread external_worker([&] {
        external_result = manager.run_next(external_executed);
    });
    {
        std::unique_lock<std::mutex> lock(external_context.mutex);
        external_context.condition.wait(lock, [&] {
            return external_context.entered;
        });
    }
    external_requested.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(external_context.mutex);
        external_context.release = true;
    }
    external_context.condition.notify_all();
    external_worker.join();
    assert(external_executed == external_committed_id);
    assert(external_result.ok());
    assert(external_result.code == ErrorCode::CompletedWithWarning);
    assert(external_result.side_effect_committed);
    assert(manager.queue().find(external_committed_id)->job.state() ==
           TransferState::Completed);
    return 0;
}
