#include "mtp_explorer/runtime_compatibility.hpp"

#include <cassert>

using namespace mtp_explorer;

int main() {
    RuntimeProbeInput ready{};
    ready.video_initialized = true;
    ready.controller_connected = true;
    ready.mtp_connected = true;
    ready.temporary_spool_available = true;
    ready.discovered_roots = 3;
    ready.writable_roots = 2;

    const RuntimeCapabilities all = evaluate_runtime_capabilities(ready);
    assert(all.input_valid);
    assert(all.can_render);
    assert(all.can_use_controller);
    assert(all.can_browse_local_storage);
    assert(all.can_write_local_storage);
    assert(all.can_browse_phone);
    assert(all.can_attempt_phone_to_ps5);
    assert(all.can_attempt_ps5_to_phone);

    RuntimeProbeInput read_only = ready;
    read_only.writable_roots = 0;
    const RuntimeCapabilities no_writes =
        evaluate_runtime_capabilities(read_only);
    assert(no_writes.input_valid);
    assert(no_writes.can_browse_local_storage);
    assert(!no_writes.can_write_local_storage);
    assert(!no_writes.can_attempt_phone_to_ps5);
    assert(no_writes.can_attempt_ps5_to_phone);

    RuntimeProbeInput no_spool = ready;
    no_spool.temporary_spool_available = false;
    const RuntimeCapabilities spool_missing =
        evaluate_runtime_capabilities(no_spool);
    assert(spool_missing.can_attempt_phone_to_ps5);
    assert(!spool_missing.can_attempt_ps5_to_phone);

    RuntimeProbeInput no_mtp = ready;
    no_mtp.mtp_connected = false;
    const RuntimeCapabilities disconnected =
        evaluate_runtime_capabilities(no_mtp);
    assert(!disconnected.can_browse_phone);
    assert(!disconnected.can_attempt_phone_to_ps5);
    assert(!disconnected.can_attempt_ps5_to_phone);

    RuntimeProbeInput no_roots = ready;
    no_roots.discovered_roots = 0;
    no_roots.writable_roots = 0;
    const RuntimeCapabilities empty =
        evaluate_runtime_capabilities(no_roots);
    assert(!empty.can_browse_local_storage);
    assert(!empty.can_attempt_phone_to_ps5);
    assert(!empty.can_attempt_ps5_to_phone);

    RuntimeProbeInput inconsistent = ready;
    inconsistent.discovered_roots = 1;
    inconsistent.writable_roots = 2;
    const RuntimeCapabilities invalid =
        evaluate_runtime_capabilities(inconsistent);
    assert(!invalid.input_valid);
    assert(!invalid.can_render);
    assert(!invalid.can_attempt_phone_to_ps5);
    assert(!invalid.can_attempt_ps5_to_phone);

    assert(probe_temporary_spool());
    return 0;
}
