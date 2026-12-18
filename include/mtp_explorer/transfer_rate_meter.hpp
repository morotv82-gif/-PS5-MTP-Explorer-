#pragma once

#include "mtp_explorer/result.hpp"

#include <cstdint>

namespace mtp_explorer {

struct TransferRateSnapshot {
    std::uint64_t transferred_bytes{0};
    std::uint64_t total_bytes{0};
    std::uint64_t elapsed_ms{0};
    std::uint64_t average_bytes_per_second{0};
    std::uint64_t estimated_remaining_seconds{0};
    bool eta_available{false};
};

// Uses caller-supplied monotonic milliseconds; no platform clock dependency.
// Speed is the average since start, avoiding unstable short-interval estimates.
class TransferRateMeter {
public:
    Status start(std::uint64_t total_bytes, std::uint64_t monotonic_ms);
    Status update(std::uint64_t transferred_bytes, std::uint64_t monotonic_ms);
    TransferRateSnapshot snapshot() const noexcept;
    bool started() const noexcept { return started_; }

private:
    bool started_{false};
    std::uint64_t total_bytes_{0};
    std::uint64_t transferred_bytes_{0};
    std::uint64_t start_ms_{0};
    std::uint64_t last_ms_{0};
};

} // namespace mtp_explorer
