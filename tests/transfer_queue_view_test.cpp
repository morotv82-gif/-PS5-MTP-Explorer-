#include "mtp_explorer/transfer_queue_view.hpp"

#include <cassert>

using namespace mtp_explorer;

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
    return 0;
}
