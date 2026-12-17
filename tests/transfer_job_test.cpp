#include "mtp_explorer/transfer_job.hpp"

#include <cassert>
#include <cstdint>

using mtp_explorer::TransferJob;
using mtp_explorer::TransferState;

int main() {
    TransferJob job("phone:/DCIM/photo.jpg", "ps5:/data/photo.jpg", 100);

    assert(job.state() == TransferState::Pending);
    assert(job.progress_percent() == 0);
    assert(!job.complete());
    assert(job.start());
    assert(!job.start());

    assert(job.update_progress(25));
    assert(job.progress_percent() == 25);
    assert(!job.update_progress(20));  // Progress cannot move backwards.
    assert(!job.update_progress(101)); // Progress cannot exceed total size.
    assert(job.update_progress(100));
    assert(job.progress_percent() == 100);
    assert(job.complete());
    assert(job.state() == TransferState::Completed);
    assert(!job.cancel());

    TransferJob failed("a", "b", 10);
    assert(failed.start());
    assert(failed.fail("simulated I/O error"));
    assert(failed.state() == TransferState::Failed);
    assert(failed.error() == "simulated I/O error");

    TransferJob cancelled("a", "b", 10);
    assert(cancelled.cancel());
    assert(cancelled.state() == TransferState::Cancelled);
    assert(!cancelled.start());

    TransferJob empty("a", "b", 0);
    assert(empty.start());
    assert(empty.complete());
    assert(empty.progress_percent() == 100);

    TransferJob large("a", "b", UINT64_MAX);
    assert(large.start());
    assert(large.update_progress(UINT64_MAX / 2));
    assert(large.progress_percent() >= 49);
    assert(large.progress_percent() <= 50);
    return 0;
}
