#include "mtp_explorer/transfer_job.hpp"

#include <utility>

namespace mtp_explorer {

TransferJob::TransferJob(std::string source, std::string destination,
                         std::uint64_t total_bytes)
    : source_(std::move(source)),
      destination_(std::move(destination)),
      total_bytes_(total_bytes) {}

bool TransferJob::is_active() const noexcept {
    return state_ == TransferState::Pending || state_ == TransferState::Running;
}

bool TransferJob::start() {
    if (state_ != TransferState::Pending) {
        return false;
    }
    state_ = TransferState::Running;
    return true;
}

bool TransferJob::update_progress(std::uint64_t transferred_bytes) {
    if (state_ != TransferState::Running ||
        transferred_bytes < transferred_bytes_ ||
        transferred_bytes > total_bytes_) {
        return false;
    }
    transferred_bytes_ = transferred_bytes;
    return true;
}

bool TransferJob::complete() {
    if (state_ != TransferState::Running ||
        transferred_bytes_ != total_bytes_) {
        return false;
    }
    state_ = TransferState::Completed;
    return true;
}

bool TransferJob::fail(std::string reason) {
    if (!is_active() || reason.empty()) {
        return false;
    }
    error_ = std::move(reason);
    state_ = TransferState::Failed;
    return true;
}

bool TransferJob::cancel() {
    if (!is_active()) {
        return false;
    }
    state_ = TransferState::Cancelled;
    return true;
}

unsigned int TransferJob::progress_percent() const noexcept {
    if (total_bytes_ == 0) {
        return state_ == TransferState::Completed ? 100U : 0U;
    }
    // Use a wider floating-point intermediate to avoid integer multiplication overflow.
    return static_cast<unsigned int>(
        (static_cast<long double>(transferred_bytes_) * 100.0L) /
        static_cast<long double>(total_bytes_));
}

} // namespace mtp_explorer
