#include "mtp_explorer/transfer_rate_meter.hpp"

#include <cmath>
#include <limits>

namespace mtp_explorer {

Status TransferRateMeter::start(std::uint64_t total_bytes,
                                std::uint64_t monotonic_ms) {
    started_ = false;
    total_bytes_ = 0;
    transferred_bytes_ = 0;
    start_ms_ = 0;
    last_ms_ = 0;

    total_bytes_ = total_bytes;
    start_ms_ = monotonic_ms;
    last_ms_ = monotonic_ms;
    started_ = true;
    return Status::success();
}

Status TransferRateMeter::update(std::uint64_t transferred_bytes,
                                 std::uint64_t monotonic_ms) {
    if (!started_) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer rate meter has not been started");
    }
    if (monotonic_ms < last_ms_ || transferred_bytes < transferred_bytes_ ||
        transferred_bytes > total_bytes_) {
        return Status::failure(ErrorCode::InvalidArgument,
                               "Transfer sample moved backwards or exceeds total size");
    }
    transferred_bytes_ = transferred_bytes;
    last_ms_ = monotonic_ms;
    return Status::success();
}

TransferRateSnapshot TransferRateMeter::snapshot() const noexcept {
    TransferRateSnapshot result;
    result.transferred_bytes = transferred_bytes_;
    result.total_bytes = total_bytes_;
    if (!started_) return result;

    result.elapsed_ms = last_ms_ - start_ms_;
    if (transferred_bytes_ == total_bytes_) {
        result.eta_available = true;
        result.estimated_remaining_seconds = 0;
        return result;
    }
    if (result.elapsed_ms == 0 || transferred_bytes_ == 0) return result;

    const long double bytes_per_second =
        static_cast<long double>(transferred_bytes_) * 1000.0L /
        static_cast<long double>(result.elapsed_ms);
    if (bytes_per_second <= 0.0L) return result;

    const long double max_value =
        static_cast<long double>(std::numeric_limits<std::uint64_t>::max());
    result.average_bytes_per_second =
        bytes_per_second >= max_value
            ? std::numeric_limits<std::uint64_t>::max()
            : static_cast<std::uint64_t>(bytes_per_second);

    if (transferred_bytes_ < total_bytes_) {
        const std::uint64_t remaining = total_bytes_ - transferred_bytes_;
        const long double seconds =
            static_cast<long double>(remaining) / bytes_per_second;
        result.estimated_remaining_seconds =
            seconds >= max_value
                ? std::numeric_limits<std::uint64_t>::max()
                : static_cast<std::uint64_t>(std::ceil(seconds));
        result.eta_available = true;
    } else {
        result.eta_available = true;
        result.estimated_remaining_seconds = 0;
    }
    return result;
}

} // namespace mtp_explorer
