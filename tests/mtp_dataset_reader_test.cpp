#include "mtp_explorer/mtp_dataset_reader.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>

using namespace mtp_explorer;

int main() {
    {
        const uint8_t bytes[] = {0x34, 0x12, 0x78, 0x56, 0x34, 0x12,
                                 0xef, 0xcd, 0xab, 0x89, 0x67, 0x45};
        size_t offset = 0;
        uint16_t a = 0;
        uint32_t b = 0;
        uint64_t c = 0;
        assert(mtp_dataset_read_u16(bytes, sizeof(bytes), &offset, &a) == MtpDatasetReadResult::Ok);
        assert(a == 0x1234 && offset == 2);
        assert(mtp_dataset_read_u32(bytes, sizeof(bytes), &offset, &b) == MtpDatasetReadResult::Ok);
        assert(b == 0x12345678u && offset == 6);
        assert(mtp_dataset_read_u64(bytes, sizeof(bytes), &offset, &c) == MtpDatasetReadResult::TruncatedInput);
        assert(offset == 6 && c == 0);
    }
    {
        const uint8_t bytes[] = {0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01};
        size_t offset = 0;
        uint64_t value = 0;
        assert(mtp_dataset_read_u64(bytes, sizeof(bytes), &offset, &value) == MtpDatasetReadResult::Ok);
        assert(value == UINT64_C(0x0102030405060708) && offset == sizeof(bytes));
    }

    {
        const uint8_t empty[] = {0};
        char out[8] = {'x'};
        size_t offset = 0, written = 99;
        assert(mtp_dataset_read_string_utf8(empty, sizeof(empty), &offset, out, sizeof(out), &written) == MtpDatasetReadResult::Ok);
        assert(offset == 1 && written == 0 && out[0] == '\0');
    }

    {
        // "A" followed by U+00E9 and the UTF-16 terminator.
        const uint8_t text[] = {3, 0x41, 0, 0xe9, 0, 0, 0};
        char out[8] = {};
        size_t offset = 0, written = 0;
        assert(mtp_dataset_read_string_utf8(text, sizeof(text), &offset, out, sizeof(out), &written) == MtpDatasetReadResult::Ok);
        assert(std::strcmp(out, "A\xc3\xa9") == 0 && written == 3 && offset == sizeof(text));
    }

    {
        // U+1F600 encoded as a valid UTF-16 surrogate pair.
        const uint8_t text[] = {3, 0x3d, 0xd8, 0x00, 0xde, 0x00, 0x00};
        char out[8] = {};
        size_t offset = 0, written = 0;
        assert(mtp_dataset_read_string_utf8(text, sizeof(text), &offset, out, sizeof(out), &written) == MtpDatasetReadResult::Ok);
        assert(std::strcmp(out, "\xf0\x9f\x98\x80") == 0 && written == 4);
    }

    {
        const uint8_t isolated_high[] = {2, 0x00, 0xd8, 0, 0};
        const uint8_t isolated_low[] = {2, 0x00, 0xdc, 0, 0};
        const uint8_t missing_nul[] = {2, 'A', 0, 'B', 0};
        const uint8_t embedded_nul[] = {3, 'A', 0, 0, 0, 0, 0};
        char out[8] = {'Q'};
        size_t offset = 0, written = 77;
        assert(mtp_dataset_read_string_utf8(isolated_high, sizeof(isolated_high), &offset, out, sizeof(out), &written) == MtpDatasetReadResult::InvalidUtf16);
        assert(offset == 0 && written == 77 && out[0] == 'Q');
        assert(mtp_dataset_read_string_utf8(isolated_low, sizeof(isolated_low), &offset, out, sizeof(out), &written) == MtpDatasetReadResult::InvalidUtf16);
        assert(offset == 0);
        assert(mtp_dataset_read_string_utf8(missing_nul, sizeof(missing_nul), &offset, out, sizeof(out), &written) == MtpDatasetReadResult::InvalidUtf16);
        assert(offset == 0);
        assert(mtp_dataset_read_string_utf8(embedded_nul, sizeof(embedded_nul), &offset, out, sizeof(out), &written) == MtpDatasetReadResult::InvalidUtf16);
        assert(offset == 0);
    }

    {
        const uint8_t truncated[] = {2, 'A', 0};
        char out[8] = {};
        size_t offset = 0, written = 0;
        assert(mtp_dataset_read_string_utf8(truncated, sizeof(truncated), &offset, out, sizeof(out), &written) == MtpDatasetReadResult::TruncatedInput);
        assert(offset == 0);
    }

    {
        const uint8_t text[] = {2, 'A', 0, 0, 0};
        char out[1] = {'Z'};
        size_t offset = 0, written = 55;
        assert(mtp_dataset_read_string_utf8(text, sizeof(text), &offset, out, sizeof(out), &written) == MtpDatasetReadResult::OutputTooSmall);
        assert(offset == 0 && written == 55 && out[0] == 'Z');
    }

    {
        const uint8_t byte[] = {1};
        size_t offset = 2;
        uint16_t value = 42;
        assert(mtp_dataset_read_u16(byte, sizeof(byte), &offset, &value) == MtpDatasetReadResult::InvalidArgument);
        assert(offset == 2 && value == 42);
    }
    return 0;
}
