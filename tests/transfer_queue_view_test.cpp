#include "mtp_explorer/transfer_queue_view.hpp"
#include "mtp_explorer/transfer_manager.hpp"

#include <cassert>
#include <cstdint>

using namespace mtp_explorer;

struct Clock { std::uint64_t now{100}; };
static std::uint64_t tick(void* p) {
    return ++static_cast<Clock*>(p)->now;
}
struct OpContext { std::uint64_t total{0}; };
static Status execute(void* opaque, TransferProgress progress, void* progress_context,
                      CancelCheck, void*) {
    auto& context = *static_cast<OpContext*>(opaque);
    if (context.total) progress(progress_context, context.total, context.total);
    return Status::success();
}

int main() {
    TransferQueue queue;
    TransferId a = 0, b = 0, c = 0;
    assert(queue.enqueue("phone:/a", "ps5:/a", 10, a).ok());
    assert(queue.enqueue("phone:/b", "ps5:/b", 20, b).ok());
    assert(queue.enqueue("phone:/c", "ps5:/c", 30, c).ok());

    TransferQueueView view(queue);
    assert(view.item_count() == 3);
    assert(view.selected() && view.selected()->id == a);
    assert(view.dispatch(TransferQueueAction::MoveUp).ok());
    assert(view.selected_index() == 0);
    assert(view.dispatch(TransferQueueAction::MoveDown).ok());
    assert(view.selected() && view.selected()->id == b);
    assert(view.dispatch(TransferQueueAction::CancelSelected).ok());
    assert(queue.find(b)->job.state() == TransferState::Cancelled);

    assert(view.dispatch(TransferQueueAction::StartNext).ok());
    assert(queue.active_id() == a);
    assert(view.selected() && view.selected()->id == a);
    assert(view.dispatch(TransferQueueAction::CancelSelected).ok());
    assert(queue.active_id() == 0);
    assert(queue.find(a)->job.state() == TransferState::Cancelled);

    assert(view.dispatch(TransferQueueAction::MoveDown).ok());
    assert(view.dispatch(TransferQueueAction::MoveDown).ok());
    assert(view.selected() && view.selected()->id == c);
    assert(view.dispatch(TransferQueueAction::StartNext).ok());
    assert(queue.active_id() == c);
    assert(view.dispatch(TransferQueueAction::CancelSelected).ok());

    TransferQueue empty;
    TransferQueueView empty_view(empty);
    assert(empty_view.selected() == nullptr);
    assert(!empty_view.dispatch(TransferQueueAction::CancelSelected).ok());
    assert(!empty_view.dispatch(TransferQueueAction::StartNext).ok());

    Clock clock;
    TransferManager manager(tick, &clock);
    OpContext operation{64};
    TransferId managed = 0;
    assert(manager.enqueue("phone:/folder/source.bin", "ps5:/games/target.bin",
                           64, execute, &operation, managed).ok());
    TransferQueueView managed_view(manager);
    auto rows = managed_view.snapshot();
    assert(rows.size() == 1);
    assert(rows[0].id == managed);
    assert(rows[0].display_name == "target.bin");
    assert(rows[0].source == "phone:/folder/source.bin");
    assert(rows[0].destination == "ps5:/games/target.bin");
    assert(rows[0].state == TransferState::Pending);
    assert(rows[0].progress_percent == 0);
    assert(rows[0].selected);
    assert(!managed_view.dispatch(TransferQueueAction::StartNext).ok());

    TransferId executed = 0;
    assert(managed_view.run_next(executed).ok());
    assert(executed == managed);
    rows = managed_view.snapshot();
    assert(rows[0].state == TransferState::Completed);
    assert(rows[0].progress_percent == 100);
    assert(rows[0].transferred_bytes == 64);
    assert(!rows[0].active);
    assert(!managed_view.run_next(executed).ok());

    OpContext pending_operation{0};
    TransferId pending = 0;
    assert(manager.enqueue("phone:/cancel.bin", "ps5:/cancel.bin", 0,
                           execute, &pending_operation, pending).ok());
    TransferQueueView cancel_view(manager);
    assert(cancel_view.dispatch(TransferQueueAction::MoveDown).ok());
    assert(cancel_view.dispatch(TransferQueueAction::CancelSelected).ok());
    assert(manager.queue().find(pending)->job.state() == TransferState::Cancelled);
    return 0;
}
