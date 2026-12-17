#include "mtp_explorer/mtp_container.hpp"

namespace mtp_explorer {
namespace {

std::uint16_t read_u16_le(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(p[0]) |
        (static_cast<std::uint16_t>(p[1]) << 8));
}

std::uint32_t read_u32_le(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(read_u16_le(p)) |
           (static_cast<std::uint32_t>(read_u16_le(p + 2)) << 16);
}

void write_u16_le(std::uint8_t* p, std::uint16_t value) noexcept {
    p[0] = static_cast<std::uint8_t>(value & 0xffu);
    p[1] = static_cast<std::uint8_t>((value >> 8) & 0xffu);
}

void write_u32_le(std::uint8_t* p, std::uint32_t value) noexcept {
    write_u16_le(p, static_cast<std::uint16_t>(value & 0xffffu));
    write_u16_le(p + 2, static_cast<std::uint16_t>(value >> 16));
}

bool valid_type(MtpContainerType type) noexcept {
    return type == MtpContainerType::Command ||
           type == MtpContainerType::Data ||
           type == MtpContainerType::Response ||
           type == MtpContainerType::Event;
}

} // namespace

bool decode_mtp_container_header(const std::uint8_t* bytes,
                                 std::size_t size,
                                 MtpContainerHeader& header,
                                 std::uint32_t max_container_size) noexcept {
    if (bytes == nullptr || size < kMtpContainerHeaderSize ||
        max_container_size < kMtpContainerHeaderSize) {
        return false;
    }

    MtpContainerHeader parsed;
    parsed.length = read_u32_le(bytes);
    parsed.type = static_cast<MtpContainerType>(read_u16_le(bytes + 4));
    parsed.code = read_u16_le(bytes + 6);
    parsed.transaction_id = read_u32_le(bytes + 8);

    if (parsed.length < kMtpContainerHeaderSize ||
        parsed.length > max_container_size ||
        !valid_type(parsed.type)) {
        return false;
    }

    header = parsed;
    return true;
}

bool encode_mtp_container_header(const MtpContainerHeader& header,
                                 std::uint8_t* output,
                                 std::size_t output_size,
                                 std::uint32_t max_container_size) noexcept {
    if (output == nullptr || output_size < kMtpContainerHeaderSize ||
        max_container_size < kMtpContainerHeaderSize ||
        header.length < kMtpContainerHeaderSize ||
        header.length > max_container_size ||
        !valid_type(header.type)) {
        return false;
    }

    write_u32_le(output, header.length);
    write_u16_le(output + 4, static_cast<std::uint16_t>(header.type));
    write_u16_le(output + 6, header.code);
    write_u32_le(output + 8, header.transaction_id);
    return true;
}

} // namespace mtp_explorer
