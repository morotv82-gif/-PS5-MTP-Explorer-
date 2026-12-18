#pragma once

#include "mtp_explorer/result.hpp"

#include <cstddef>
#include <cstdint>

namespace mtp_explorer {

// Implemented by the USB-host adapter. Callbacks may complete a short transfer;
// the session repeats successful calls until the requested byte count is reached.
// For a non-zero request, success must report 1..size bytes. Reporting zero or
// more than size is an I/O contract violation. On failure, the returned Status
// is propagated and the active MTP transaction is abandoned. Platform adapters
// should handle retryable OS interruptions (for example EINTR) internally.
struct MtpTransport {
    void* context{nullptr};
    Status (*bulk_write)(void* context, const std::uint8_t* data,
                         std::size_t size, std::size_t& transferred){nullptr};
    Status (*bulk_read)(void* context, std::uint8_t* data,
                        std::size_t size, std::size_t& transferred){nullptr};
};

} // namespace mtp_explorer
