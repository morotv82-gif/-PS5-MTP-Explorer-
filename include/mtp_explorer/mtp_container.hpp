#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mtp_explorer {

enum class MtpContainerType : uint16_t {
    Undefined = 0,
    Command = 1,
    Data = 2,
    Response = 3,
    Event = 4
};

struct MtpContainerHeader {
    uint32_t length{0};
    MtpContainerType type{MtpContainerType::Undefined};
    uint16_t code{0};
    uint32_t transaction_id{0};
};

constexpr size_t kMtpContainerHeaderSize = 12;
constexpr uint32_t kDefaultMaxMtpContainerSize = 1024u * 1024u;

// Decodes only the fixed 12-byte header. It does not consume or own payload data.
bool decode_mtp_container_header(const uint8_t* bytes,
                                 size_t size,
                                 MtpContainerHeader& header,
                                 uint32_t max_container_size =
                                     kDefaultMaxMtpContainerSize) noexcept;

// Encodes a fixed header into caller-owned storage.
bool encode_mtp_container_header(const MtpContainerHeader& header,
                                 uint8_t* output,
                                 size_t output_size,
                                 uint32_t max_container_size =
                                     kDefaultMaxMtpContainerSize) noexcept;

} // namespace mtp_explorer
