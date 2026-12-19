#pragma once

#include "mtp_explorer/mtp_container.hpp"

#include <stddef.h>
#include <stdint.h>

namespace mtp_explorer {

// Fixed-capacity representation of an MTP Response container.
// MTP response containers carry at most five uint32 parameters.
struct MtpResponse {
    uint16_t code;
    uint32_t transaction_id;
    uint32_t parameters[5];
    size_t parameter_count;
};

// Decodes a response from its fixed header and separately-read parameter bytes.
// The output is unchanged on failure. No allocation or C++ STL is used.
bool decode_mtp_response(const uint8_t* header,
                         size_t header_size,
                         const uint8_t* parameter_bytes,
                         size_t parameter_size,
                         uint32_t expected_transaction_id,
                         uint32_t max_container_size,
                         MtpResponse& response) noexcept;

} // namespace mtp_explorer
