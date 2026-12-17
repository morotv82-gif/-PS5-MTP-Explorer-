#pragma once

#include <cstddef>
#include <cstdint>

namespace mtp_explorer {

enum class MtpContainerType : std::uint16_t {
    Undefined = 0,
    Command = 1,
    Data = 2,
    Response = 3,
    Event = 4
};

struct MtpContainerHeader {
    std::uint32_t length{0};
    MtpContainerType type{MtpContainerType::Undefined};
    std::uint16_t code{0};
    std::uint32_t transaction_id{0};
};

constexpr std::size_t kMtpContainerHeaderSize = 12;
constexpr std::uint32_t kDefaultMaxMtpContainerSize = 1024u * 1024u;

// Decodes only the fixed 12-byte header. It does not consume or own payload data.
bool decode_mtp_container_header(const std::uint8_t* bytes,
                                 std::size_t size,
                                 MtpContainerHeader& header,
                                 std::uint32_t max_container_size =
                                     kDefaultMaxMtpContainerSize) noexcept;

// Encodes a fixed header into caller-owned storage.
bool encode_mtp_container_header(const MtpContainerHeader& header,
                                 std::uint8_t* output,
                                 std::size_t output_size,
                                 std::uint32_t max_container_size =
                                     kDefaultMaxMtpContainerSize) noexcept;

} // namespace mtp_explorer
