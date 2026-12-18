#include "mtp_explorer/transfer_coordinator.hpp"

#include <cassert>

using namespace mtp_explorer;

int main() {
    TransferCoordinator coordinator;
    TransferId first = 0, second = 0, active = 0;
    assert(coordinator.enqueue("phone:/large.bin", "ps5:/large.bin", 10000, first).ok());
    assert(coordinator.enqueue("phone:/small.bin", "ps5:/small.bin", 100, second).ok());

    assert(coordinator.start_next(1000, active).ok());
    assert(active == first);
    assert(coordinator.measured_transfer_id() == first);
    assert(coordinator.report_progress(first, 2000, 2000).ok());
    auto rate = coordinator.active_rate();
    assert(rate.transferred_bytes == 2000);
    assert(rate.average_bytes_per_second == 2000);
    assert(rate.estimated_remaining_seconds == 4);

    assert(!coordinator.report_progress(second, 1, 2100).ok());
    assert(!coordinator.report_progress(first, 1000, 2100).ok());
    assert(coordinator.report_progress(first, 10000, 5000).ok());
    assert(coordinator.complete(first).ok());
    assert(coordinator.measured_transfer_id() == 0);
    assert(coordinator.active_rate().transferred_bytes == 0);

    assert(coordinator.start_next(6000, active).ok());
    assert(active == second);
    assert(coordinator.cancel(second).ok());
    assert(coordinator.queue().active_id() == 0);
    assert(coordinator.measured_transfer_id() == 0);
    return 0;
}
