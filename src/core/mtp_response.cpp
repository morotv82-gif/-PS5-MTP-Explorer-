#include "mtp_explorer/mtp_response.hpp"

namespace mtp_explorer {
namespace {

uint32_t read_u32_le(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

} // namespace

bool decode_mtp_response(const uint8_t* header,
                         size_t header_size,
                         const uint8_t* parameter_bytes,
                         size_t parameter_size,
                         uint32_t expected_transaction_id,
                         uint32_t max_container_size,
                         MtpResponse& response) noexcept {
    MtpContainerHeader container{};
    if (!decode_mtp_container_header(header, header_size, container,
                                     max_container_size) ||
        container.type != MtpContainerType::Response ||
        container.transaction_id != expected_transaction_id ||
        container.length < kMtpContainerHeaderSize ||
        container.length > kMtpContainerHeaderSize + 20 ||
        ((container.length - kMtpContainerHeaderSize) % 4) != 0) {
        return false;
    }

    const size_t expected_parameter_size =
        static_cast<size_t>(container.length - kMtpContainerHeaderSize);
    if (parameter_size != expected_parameter_size ||
        (parameter_size != 0 && parameter_bytes == nullptr)) {
        return false;
    }

    MtpResponse parsed{};
    parsed.code = container.code;
    parsed.transaction_id = container.transaction_id;
    parsed.parameter_count = parameter_size / 4;
    for (size_t i = 0; i < parsed.parameter_count; ++i) {
        parsed.parameters[i] = read_u32_le(parameter_bytes + i * 4);
    }

    response = parsed;
    return true;
}

} // namespace mtp_explorer
