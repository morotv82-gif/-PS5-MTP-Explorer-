#pragma once

#include "mtp_explorer/mtp_transport.hpp"

#include <cstddef>
#include <cstdint>

namespace mtp_explorer {

// Small adapter boundary between MTP and a platform USB FS implementation.
// The platform callback returns zero on success or a positive errno value.
struct MtpUsbFsBulkOps {
    void* context{nullptr};
    int (*bulk_read)(void* context, std::uint8_t* buffer, std::uint32_t capacity,
                     std::uint16_t timeout_ms, std::uint32_t* transferred){nullptr};
    int (*bulk_write)(void* context, const std::uint8_t* buffer, std::uint32_t size,
                      std::uint16_t timeout_ms, std::uint32_t* transferred){nullptr};
};

class MtpUsbFsTransportContext {
public:
    explicit MtpUsbFsTransportContext(MtpUsbFsBulkOps ops,
                                      std::uint16_t timeout_ms = 5000) noexcept
        : ops_(ops), timeout_ms_(timeout_ms) {}

    MtpTransport transport() noexcept {
        return MtpTransport{this, &write_callback, &read_callback};
    }

private:
    static Status write_callback(void* context, const std::uint8_t* data,
                                 std::size_t size, std::size_t& transferred);
    static Status read_callback(void* context, std::uint8_t* data,
                                std::size_t size, std::size_t& transferred);
    static Status map_error(int error, const char* direction);

    MtpUsbFsBulkOps ops_;
    std::uint16_t timeout_ms_;
};

} // namespace mtp_explorer
