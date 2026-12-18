#pragma once

#include <cstddef>

namespace mtp_explorer {

// Values sampled by the platform adapter at startup and after reconnects.
// These are runtime observations, not firmware-version claims.
struct RuntimeProbeInput {
    bool video_initialized{false};
    bool controller_connected{false};
    bool mtp_connected{false};
    bool temporary_spool_available{false};
    std::size_t discovered_roots{0};
    std::size_t writable_roots{0};
};

struct RuntimeCapabilities {
    bool input_valid{false};
    bool can_render{false};
    bool can_use_controller{false};
    bool can_browse_local_storage{false};
    bool can_write_local_storage{false};
    bool can_browse_phone{false};
    bool can_attempt_phone_to_ps5{false};
    bool can_attempt_ps5_to_phone{false};
    bool temporary_spool_available{false};
    std::size_t discovered_roots{0};
    std::size_t writable_roots{0};
};

// Checks that the C runtime's temporary-file facility can create, write,
// flush, rewind, read back, and close a one-byte spool. It does not prove
// that enough free space exists for a large transfer.
bool probe_temporary_spool() noexcept;

// Converts platform observations into conservative feature availability.
// Invalid root counts fail closed rather than advertising write capability.
RuntimeCapabilities evaluate_runtime_capabilities(
    const RuntimeProbeInput& input) noexcept;

} // namespace mtp_explorer
