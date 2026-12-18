#include "mtp_explorer/mtp_command.hpp"

namespace mtp_explorer {
namespace {

void write_u32_le(uint8_t* p, uint32_t value) noexcept {
    p[0] = static_cast<uint8_t>(value);
    p[1] = static_cast<uint8_t>(value >> 8);
    p[2] = static_cast<uint8_t>(value >> 16);
    p[3] = static_cast<uint8_t>(value >> 24);
}

} // namespace

bool encode_mtp_command(uint16_t operation,
                        uint32_t transaction_id,
                        const uint32_t* parameters,
                        size_t parameter_count,
                        uint32_t max_container_size,
                        uint8_t* output,
                        size_t output_capacity,
                        size_t& output_size) noexcept {
    if (!output || parameter_count > kMtpMaxCommandParameters ||
        (parameter_count != 0 && !parameters)) {
        return false;
    }

    const size_t length = kMtpContainerHeaderSize + parameter_count * 4;
    if (length > output_capacity || length > max_container_size ||
        length > UINT32_MAX) {
        return false;
    }

    uint8_t encoded[kMtpMaxCommandSize] = {};
    const MtpContainerHeader header{
        static_cast<uint32_t>(length), MtpContainerType::Command,
        operation, transaction_id
    };
    if (!encode_mtp_container_header(header, encoded, sizeof(encoded),
                                     max_container_size)) {
        return false;
    }
    for (size_t i = 0; i < parameter_count; ++i) {
        write_u32_le(encoded + kMtpContainerHeaderSize + i * 4, parameters[i]);
    }

    for (size_t i = 0; i < length; ++i) output[i] = encoded[i];
    output_size = length;
    return true;
}

} // namespace mtp_explorer
