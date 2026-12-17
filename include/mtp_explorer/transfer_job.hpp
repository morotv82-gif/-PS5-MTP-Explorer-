#pragma once

#include <cstdint>
#include <string>

namespace mtp_explorer {

enum class TransferState {
    Pending,
    Running,
    Completed,
    Failed,
    Cancelled
};

class TransferJob {
public:
    TransferJob(std::string source, std::string destination,
                std::uint64_t total_bytes);

    bool start();
    bool update_progress(std::uint64_t transferred_bytes);
    bool complete();
    bool fail(std::string reason);
    bool cancel();

    const std::string& source() const noexcept { return source_; }
    const std::string& destination() const noexcept { return destination_; }
    const std::string& error() const noexcept { return error_; }
    TransferState state() const noexcept { return state_; }
    std::uint64_t total_bytes() const noexcept { return total_bytes_; }
    std::uint64_t transferred_bytes() const noexcept { return transferred_bytes_; }

    // Returns 0 for an empty transfer; otherwise an integer percentage [0, 100].
    unsigned int progress_percent() const noexcept;

private:
    bool is_active() const noexcept;

    std::string source_;
    std::string destination_;
    std::string error_;
    std::uint64_t total_bytes_{0};
    std::uint64_t transferred_bytes_{0};
    TransferState state_{TransferState::Pending};
};

} // namespace mtp_explorer
