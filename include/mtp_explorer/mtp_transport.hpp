#pragma once

#include "mtp_explorer/result.hpp"

#include <cstddef>
#include <cstdint>

namespace mtp_explorer {

// Implemented by the PS5 USB-host adapter. Callbacks must perform blocking
// bulk transfers and report the exact number of bytes transferred.
struct MtpTransport {
    void* context{nullptr};
    Status (*bulk_write)(void* context, const std::uint8_t* data,
                         std::size_t size, std::size_t& transferred){nullptr};
    Status (*bulk_read)(void* context, std::uint8_t* data,
                        std::size_t size, std::size_t& transferred){nullptr};
};

} // namespace mtp_explorer
