#include "mtp_explorer/transfer_queue.hpp"

#include <cassert>
#include <cstdint>

using namespace mtp_explorer;

int main() {
    TransferQueue queue;
    TransferId first = 99;
    TransferId second = 99;
    TransferId third = 99;

    assert(!queue.enqueue("", "ps5:/a", 10, first).ok());
    assert(first == 0);
    assert(queue.enqueue("phone:/a", "ps5:/a", 100, first).ok());
    assert(queue.enqueue("phone:/b", "ps5:/b", 50, second).ok());
    assert(queue.enqueue("phone:/c", "ps5:/c", 0, third).ok());
    assert(first == 1 && second == 2 && third == 3);
    assert(queue.size() == 3);
    assert(queue.pending_count() == 3);
    assert(queue.active_id() == 0);

    TransferId active = 0;
    assert(queue.start_next(active).ok());
    assert(active == first && queue.active_id() == first);
    assert(queue.pending_count() == 2);
    assert(!queue.start_next(active).ok());
    assert(!queue.update_active_progress(second, 1).ok());
    assert(!queue.update_active_progress(first, 101).ok());
    assert(queue.update_active_progress(first, 40).ok());
    assert(!queue.update_active_progress(first, 20).ok());
    assert(!queue.complete_active(first).ok());
    assert(queue.update_active_progress(first, 100).ok());
    assert(queue.complete_active(first).ok());
    assert(queue.active_id() == 0);
    assert(queue.find(first)->job.state() == TransferState::Completed);

    assert(queue.cancel(second).ok());
    assert(queue.find(second)->job.state() == TransferState::Cancelled);
    assert(queue.pending_count() == 1);

    assert(queue.start_next(active).ok());
    assert(active == third);
    assert(queue.complete_active(third).ok()); // Zero-byte job.
    assert(queue.find(third)->job.progress_percent() == 100);

    TransferId fourth = 0;
    assert(queue.enqueue("phone:/d", "ps5:/d", 5, fourth).ok());
    assert(queue.start_next(active).ok());
    assert(active == fourth);
    assert(!queue.fail_active(fourth, "").ok());
    assert(queue.fail_active(fourth, "USB disconnected").ok());
    assert(queue.find(fourth)->job.state() == TransferState::Failed);
    assert(queue.find(fourth)->job.error() == "USB disconnected");
    assert(!queue.cancel(fourth).ok());
    assert(!queue.start_next(active).ok());
    return 0;
}
