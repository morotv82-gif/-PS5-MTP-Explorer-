#pragma once

#include "mtp_explorer/mtp_container.hpp"

#include <stddef.h>
#include <stdint.h>

namespace mtp_explorer {

constexpr size_t kMtpMaxCommandParameters = 5;
constexpr size_t kMtpMaxCommandSize =
    kMtpContainerHeaderSize + kMtpMaxCommandParameters * 4;

// Encodes a complete MTP Command container into caller-owned fixed storage.
// The output buffer is unchanged on failure. No allocation or C++ STL is used.
bool encode_mtp_command(uint16_t operation,
                        uint32_t transaction_id,
                        const uint32_t* parameters,
                        size_t parameter_count,
                        uint32_t max_container_size,
                        uint8_t* output,
                        size_t output_capacity,
                        size_t& output_size) noexcept;

} // namespace mtp_explorer
