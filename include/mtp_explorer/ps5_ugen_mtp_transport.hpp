#pragma once

#include "mtp_explorer/mtp_transport.hpp"

#include <cstdint>
#include <memory>

namespace mtp_explorer {

// PS5-only adapter over the FreeBSD UGEN 2.0 backend. It opens the first
// connected host-mode Still Image/MTP interface with bulk IN and OUT endpoints.
// It never detaches a kernel driver automatically.
class Ps5UgenMtpTransport {
public:
    Ps5UgenMtpTransport();
    ~Ps5UgenMtpTransport();

    Ps5UgenMtpTransport(const Ps5UgenMtpTransport&) = delete;
    Ps5UgenMtpTransport& operator=(const Ps5UgenMtpTransport&) = delete;
    Ps5UgenMtpTransport(Ps5UgenMtpTransport&&) = delete;
    Ps5UgenMtpTransport& operator=(Ps5UgenMtpTransport&&) = delete;

    Status open_first_mtp_device();
    void close() noexcept;

    MtpTransport transport() noexcept;
    bool is_open() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    static Status bulk_write_callback(void* context, const std::uint8_t* data,
                                      std::size_t size, std::size_t& transferred);
    static Status bulk_read_callback(void* context, std::uint8_t* data,
                                     std::size_t size, std::size_t& transferred);
};

}  // namespace mtp_explorer
