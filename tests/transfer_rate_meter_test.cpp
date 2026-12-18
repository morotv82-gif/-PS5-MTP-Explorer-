#include "mtp_explorer/transfer_rate_meter.hpp"

#include <cassert>
#include <cstdint>
#include <limits>

using namespace mtp_explorer;

int main() {
    TransferRateMeter meter;
    assert(!meter.update(1, 1000).ok());
    assert(meter.start(10000, 5000).ok());

    auto initial = meter.snapshot();
    assert(initial.transferred_bytes == 0);
    assert(initial.average_bytes_per_second == 0);
    assert(!initial.eta_available);

    assert(meter.update(2000, 6000).ok());
    auto first = meter.snapshot();
    assert(first.elapsed_ms == 1000);
    assert(first.average_bytes_per_second == 2000);
    assert(first.eta_available);
    assert(first.estimated_remaining_seconds == 4);

    assert(!meter.update(1999, 6100).ok());
    assert(!meter.update(2001, 5999).ok());
    assert(!meter.update(10001, 6100).ok());

    assert(meter.update(5000, 7000).ok());
    auto middle = meter.snapshot();
    assert(middle.average_bytes_per_second == 2500);
    assert(middle.estimated_remaining_seconds == 2);

    assert(meter.update(10000, 9000).ok());
    auto done = meter.snapshot();
    assert(done.average_bytes_per_second == 2500);
    assert(done.eta_available);
    assert(done.estimated_remaining_seconds == 0);

    TransferRateMeter zero;
    assert(zero.start(0, 123).ok());
    assert(zero.update(0, 123).ok());
    assert(zero.snapshot().eta_available);
    assert(zero.snapshot().estimated_remaining_seconds == 0);

    TransferRateMeter huge;
    assert(huge.start(UINT64_MAX, 0).ok());
    assert(huge.update(UINT64_MAX / 2, 1).ok());
    assert(huge.snapshot().average_bytes_per_second > 0);
    return 0;
}
