#include "mtp_explorer/mtp_device_info.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <string>
#include <vector>

namespace mtp_explorer {
namespace {

constexpr std::uint32_t kMaxArrayEntries = 4096;
constexpr std::size_t kMaxStringCodeUnits = 255;

class Reader {
public:
    Reader(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}

    bool u16(std::uint16_t& value) {
        if (!has(2)) return false;
        value = static_cast<std::uint16_t>(data_[offset_]) |
                static_cast<std::uint16_t>(data_[offset_ + 1] << 8);
        offset_ += 2;
        return true;
    }

    bool u32(std::uint32_t& value) {
        if (!has(4)) return false;
        value = static_cast<std::uint32_t>(data_[offset_]) |
                (static_cast<std::uint32_t>(data_[offset_ + 1]) << 8) |
                (static_cast<std::uint32_t>(data_[offset_ + 2]) << 16) |
                (static_cast<std::uint32_t>(data_[offset_ + 3]) << 24);
        offset_ += 4;
        return true;
    }

    bool array_u16(std::vector<std::uint16_t>& values) {
        std::uint32_t count = 0;
        if (!u32(count) || count > kMaxArrayEntries ||
            static_cast<std::size_t>(count) > remaining() / 2) return false;
        values.clear();
        values.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            std::uint16_t value = 0;
            if (!u16(value)) return false;
            values.push_back(value);
        }
        return true;
    }

    bool string(std::string& value) {
        if (!has(1)) return false;
        const std::size_t units = data_[offset_++];
        if (units == 0) {
            value.clear();
            return true;
        }
        if (units > kMaxStringCodeUnits || units > remaining() / 2) return false;

        std::vector<std::uint16_t> utf16;
        utf16.reserve(units);
        for (std::size_t i = 0; i < units; ++i) {
            std::uint16_t unit = 0;
            if (!u16(unit)) return false;
            utf16.push_back(unit);
        }
        if (utf16.back() != 0) return false;
        utf16.pop_back();

        std::string decoded;
        for (std::size_t i = 0; i < utf16.size(); ++i) {
            std::uint32_t cp = utf16[i];
            if (cp >= 0xd800 && cp <= 0xdbff) {
                if (i + 1 >= utf16.size()) return false;
                const std::uint32_t low = utf16[++i];
                if (low < 0xdc00 || low > 0xdfff) return false;
                cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
            } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                return false;
            }
            append_utf8(decoded, cp);
        }
        value = std::move(decoded);
        return true;
    }

    std::size_t remaining() const { return size_ - offset_; }
    bool finished() const { return offset_ == size_; }

private:
    bool has(std::size_t count) const {
        return count <= size_ - offset_;
    }

    static void append_utf8(std::string& out, std::uint32_t cp) {
        if (cp <= 0x7f) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7ff) {
            out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else if (cp <= 0xffff) {
            out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else {
            out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        }
    }

    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t offset_{0};
};

} // namespace

Status parse_mtp_device_info(const std::uint8_t* data, std::size_t size,
                             MtpDeviceInfo& output) {
    if (data == nullptr || size == 0) {
        return Status::failure(ErrorCode::InvalidArgument, "DeviceInfo dataset is empty");
    }

    Reader reader(data, size);
    MtpDeviceInfo parsed;
    if (!reader.u16(parsed.standard_version) ||
        !reader.u32(parsed.vendor_extension_id) ||
        !reader.u16(parsed.vendor_extension_version) ||
        !reader.string(parsed.vendor_extension_description) ||
        !reader.u16(parsed.functional_mode) ||
        !reader.array_u16(parsed.operations_supported) ||
        !reader.array_u16(parsed.events_supported) ||
        !reader.array_u16(parsed.device_properties_supported) ||
        !reader.array_u16(parsed.capture_formats) ||
        !reader.array_u16(parsed.playback_formats) ||
        !reader.string(parsed.manufacturer) ||
        !reader.string(parsed.model) ||
        !reader.string(parsed.device_version) ||
        !reader.string(parsed.serial_number) ||
        !reader.finished()) {
        return Status::failure(ErrorCode::ProtocolError,
                               "Malformed MTP DeviceInfo dataset");
    }

    output = std::move(parsed);
    return Status::success();
}

} // namespace mtp_explorer
