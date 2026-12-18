#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mtp_explorer {

// Results distinguish malformed wire data from a valid value that does not fit.
enum class MtpDatasetReadResult : uint8_t {
    Ok = 0,
    InvalidArgument,
    TruncatedInput,
    InvalidUtf16,
    OutputTooSmall
};

// Reads little-endian scalar values without unaligned loads. On failure,
// offset and output value are left unchanged.
MtpDatasetReadResult mtp_dataset_read_u16(const uint8_t* data, size_t size,
                                          size_t* offset, uint16_t* value) noexcept;
MtpDatasetReadResult mtp_dataset_read_u32(const uint8_t* data, size_t size,
                                          size_t* offset, uint32_t* value) noexcept;
MtpDatasetReadResult mtp_dataset_read_u64(const uint8_t* data, size_t size,
                                          size_t* offset, uint64_t* value) noexcept;

// Reads one MTP string (8-bit UTF-16 code-unit count including the final NUL)
// and converts it to UTF-8. output_capacity includes room for the UTF-8 NUL.
// On every failure, offset and output_size remain unchanged and output is not
// modified. The output buffer must not overlap the input dataset. On success,
// output_size excludes the terminating UTF-8 NUL.
MtpDatasetReadResult mtp_dataset_read_string_utf8(
    const uint8_t* data, size_t size, size_t* offset,
    char* output, size_t output_capacity, size_t* output_size) noexcept;

} // namespace mtp_explorer
