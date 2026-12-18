#include "mtp_explorer/transfer_manager.hpp"

#include <cassert>
#include <cstdint>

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
    return 0;
}
