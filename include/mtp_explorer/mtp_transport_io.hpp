#pragma once

#include "mtp_explorer/mtp_transport.hpp"

#include <cstddef>
#include <cstdint>

namespace mtp_explorer {

// Completes exact-length bulk transfers over callbacks that may return short
// successful transfers. A successful callback must make forward progress.
class MtpTransportIO {
public:
    explicit MtpTransportIO(MtpTransport transport) noexcept
        : transport_(transport) {}

    Status write_all(const std::uint8_t* data, std::size_t size) const;
    Status read_all(std::uint8_t* data, std::size_t size) const;

private:
    MtpTransport transport_;
};

} // namespace mtp_explorer
