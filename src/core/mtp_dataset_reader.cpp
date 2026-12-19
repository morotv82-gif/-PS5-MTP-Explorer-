#include "mtp_explorer/mtp_dataset_reader.hpp"

namespace mtp_explorer {
namespace {

bool valid_cursor(const uint8_t* data, size_t size, const size_t* offset) noexcept {
    return data != nullptr && offset != nullptr && *offset <= size;
}

uint16_t load_u16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
        (static_cast<uint16_t>(p[1]) << 8));
}

size_t utf8_width(uint32_t cp) noexcept {
    if (cp <= 0x7fu) return 1;
    if (cp <= 0x7ffu) return 2;
    if (cp <= 0xffffu) return 3;
    if (cp <= 0x10ffffu) return 4;
    return 0;
}

size_t encode_utf8(uint32_t cp, char* out) noexcept {
    if (cp <= 0x7fu) {
        out[0] = static_cast<char>(cp);
        return 1;
    }
    if (cp <= 0x7ffu) {
        out[0] = static_cast<char>(0xc0u | (cp >> 6));
        out[1] = static_cast<char>(0x80u | (cp & 0x3fu));
        return 2;
    }
    if (cp <= 0xffffu) {
        out[0] = static_cast<char>(0xe0u | (cp >> 12));
        out[1] = static_cast<char>(0x80u | ((cp >> 6) & 0x3fu));
        out[2] = static_cast<char>(0x80u | (cp & 0x3fu));
        return 3;
    }
    out[0] = static_cast<char>(0xf0u | (cp >> 18));
    out[1] = static_cast<char>(0x80u | ((cp >> 12) & 0x3fu));
    out[2] = static_cast<char>(0x80u | ((cp >> 6) & 0x3fu));
    out[3] = static_cast<char>(0x80u | (cp & 0x3fu));
    return 4;
}

} // namespace

MtpDatasetReadResult mtp_dataset_read_u16(const uint8_t* data, size_t size,
                                          size_t* offset, uint16_t* value) noexcept {
    if (!valid_cursor(data, size, offset) || value == nullptr)
        return MtpDatasetReadResult::InvalidArgument;
    if (size - *offset < 2) return MtpDatasetReadResult::TruncatedInput;
    const uint16_t parsed = load_u16(data + *offset);
    *value = parsed;
    *offset += 2;
    return MtpDatasetReadResult::Ok;
}

MtpDatasetReadResult mtp_dataset_read_u32(const uint8_t* data, size_t size,
                                          size_t* offset, uint32_t* value) noexcept {
    if (!valid_cursor(data, size, offset) || value == nullptr)
        return MtpDatasetReadResult::InvalidArgument;
    if (size - *offset < 4) return MtpDatasetReadResult::TruncatedInput;
    const uint32_t parsed = static_cast<uint32_t>(load_u16(data + *offset)) |
        (static_cast<uint32_t>(load_u16(data + *offset + 2)) << 16);
    *value = parsed;
    *offset += 4;
    return MtpDatasetReadResult::Ok;
}

MtpDatasetReadResult mtp_dataset_read_u64(const uint8_t* data, size_t size,
                                          size_t* offset, uint64_t* value) noexcept {
    if (!valid_cursor(data, size, offset) || value == nullptr)
        return MtpDatasetReadResult::InvalidArgument;
    if (size - *offset < 8) return MtpDatasetReadResult::TruncatedInput;
    const uint64_t low = static_cast<uint64_t>(load_u16(data + *offset)) |
        (static_cast<uint64_t>(load_u16(data + *offset + 2)) << 16);
    const uint64_t high = static_cast<uint64_t>(load_u16(data + *offset + 4)) |
        (static_cast<uint64_t>(load_u16(data + *offset + 6)) << 16);
    *value = low | (high << 32);
    *offset += 8;
    return MtpDatasetReadResult::Ok;
}

MtpDatasetReadResult mtp_dataset_read_string_utf8(
    const uint8_t* data, size_t size, size_t* offset,
    char* output, size_t output_capacity, size_t* output_size) noexcept {
    if (!valid_cursor(data, size, offset) || output == nullptr ||
        output_capacity == 0 || output_size == nullptr)
        return MtpDatasetReadResult::InvalidArgument;
    if (*offset >= size) return MtpDatasetReadResult::TruncatedInput;

    const size_t start = *offset;
    const size_t units = data[start];
    if (units == 0) {
        output[0] = '\0';
        *output_size = 0;
        *offset = start + 1;
        return MtpDatasetReadResult::Ok;
    }

    // The count includes a final UTF-16 NUL code unit.
    if (units > (size - start - 1) / 2)
        return MtpDatasetReadResult::TruncatedInput;
    const size_t string_start = start + 1;
    const size_t terminator_index = units - 1;
    const size_t terminator_offset = string_start + terminator_index * 2;
    if (load_u16(data + terminator_offset) != 0)
        return MtpDatasetReadResult::InvalidUtf16;

    size_t required = 0;
    size_t i = 0;
    while (i < terminator_index) {
        const uint16_t first = load_u16(data + string_start + i * 2);
        uint32_t cp = first;
        if (first == 0) return MtpDatasetReadResult::InvalidUtf16;
        if (first >= 0xd800u && first <= 0xdbffu) {
            if (i + 1 >= terminator_index)
                return MtpDatasetReadResult::InvalidUtf16;
            const uint16_t second = load_u16(data + string_start + (i + 1) * 2);
            if (second < 0xdc00u || second > 0xdfffu)
                return MtpDatasetReadResult::InvalidUtf16;
            cp = 0x10000u + ((static_cast<uint32_t>(first) - 0xd800u) << 10) +
                 (static_cast<uint32_t>(second) - 0xdc00u);
            i += 2;
        } else {
            if (first >= 0xdc00u && first <= 0xdfffu)
                return MtpDatasetReadResult::InvalidUtf16;
            ++i;
        }
        const size_t width = utf8_width(cp);
        if (width == 0 || required > static_cast<size_t>(-1) - width)
            return MtpDatasetReadResult::InvalidUtf16;
        required += width;
    }

    if (required >= output_capacity)
        return MtpDatasetReadResult::OutputTooSmall;

    size_t written = 0;
    i = 0;
    while (i < terminator_index) {
        const uint16_t first = load_u16(data + string_start + i * 2);
        uint32_t cp = first;
        if (first >= 0xd800u && first <= 0xdbffu) {
            const uint16_t second = load_u16(data + string_start + (i + 1) * 2);
            cp = 0x10000u + ((static_cast<uint32_t>(first) - 0xd800u) << 10) +
                 (static_cast<uint32_t>(second) - 0xdc00u);
            i += 2;
        } else {
            ++i;
        }
        written += encode_utf8(cp, output + written);
    }
    output[written] = '\0';
    *output_size = written;
    *offset = string_start + units * 2;
    return MtpDatasetReadResult::Ok;
}

} // namespace mtp_explorer
