#include "mtp_explorer/runtime_compatibility.hpp"

#include <cstdio>

namespace mtp_explorer {

bool probe_temporary_spool() noexcept {
    std::FILE* file = std::tmpfile();
    if (!file) return false;

    const unsigned char marker = 0xA5;
    unsigned char received = 0;
    const bool wrote = std::fwrite(&marker, 1, 1, file) == 1;
    const bool flushed = wrote && std::fflush(file) == 0;
    const bool rewound = flushed && std::fseek(file, 0, SEEK_SET) == 0;
    const bool read = rewound && std::fread(&received, 1, 1, file) == 1;
    const bool closed = std::fclose(file) == 0;
    return read && closed && received == marker;
}

RuntimeCapabilities evaluate_runtime_capabilities(
    const RuntimeProbeInput& input) noexcept {
    RuntimeCapabilities result{};
    result.discovered_roots = input.discovered_roots;
    result.writable_roots = input.writable_roots;
    result.temporary_spool_available = input.temporary_spool_available;

    if (input.writable_roots > input.discovered_roots) return result;

    result.input_valid = true;
    result.can_render = input.video_initialized;
    result.can_use_controller = input.controller_connected;
    result.can_browse_local_storage = input.discovered_roots != 0;
    result.can_write_local_storage = input.writable_roots != 0;
    result.can_browse_phone = input.mtp_connected;

    // The source/destination providers still perform per-operation checks.
    // These flags mean the required runtime prerequisites are present, not
    // that a particular phone or filesystem has granted write permission.
    result.can_attempt_phone_to_ps5 =
        input.mtp_connected && result.can_write_local_storage;
    result.can_attempt_ps5_to_phone =
        input.mtp_connected && input.temporary_spool_available &&
        result.can_browse_local_storage;
    return result;
}

} // namespace mtp_explorer
