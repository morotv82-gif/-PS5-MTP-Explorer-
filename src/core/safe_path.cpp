#include "mtp_explorer/safe_path.hpp"

#include <cstdint>

namespace mtp_explorer {
namespace {

bool valid_utf8(const std::string& value) {
    std::size_t i = 0;
    while (i < value.size()) {
        const auto lead = static_cast<unsigned char>(value[i]);
        if (lead <= 0x7f) {
            ++i;
            continue;
        }

        std::uint32_t code = 0;
        std::size_t count = 0;
        if (lead >= 0xc2 && lead <= 0xdf) {
            code = lead & 0x1f;
            count = 1;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            code = lead & 0x0f;
            count = 2;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            code = lead & 0x07;
            count = 3;
        } else {
            return false;
        }
        if (i + count >= value.size()) return false;
        for (std::size_t j = 1; j <= count; ++j) {
            const auto next = static_cast<unsigned char>(value[i + j]);
            if ((next & 0xc0) != 0x80) return false;
            code = (code << 6) | (next & 0x3f);
        }
        if ((count == 2 && code < 0x800) ||
            (count == 3 && code < 0x10000) ||
            (code >= 0xd800 && code <= 0xdfff) || code > 0x10ffff) {
            return false;
        }
        i += count + 1;
    }
    return true;
}

} // namespace

Status validate_relative_path(const std::string& path) {
    if (path.empty() || path.size() > 4096 || !valid_utf8(path)) {
        return Status::failure(ErrorCode::InvalidArgument, "Path is empty, too long, or invalid UTF-8");
    }
    if (path.front() == '/' || path.front() == '\\' ||
        path.find('\\') != std::string::npos ||
        path.find(':') != std::string::npos) {
        return Status::failure(ErrorCode::InvalidArgument, "Absolute or platform-specific path syntax is not allowed");
    }

    std::size_t segment_start = 0;
    while (segment_start <= path.size()) {
        const auto separator = path.find('/', segment_start);
        const auto end = separator == std::string::npos ? path.size() : separator;
        const auto length = end - segment_start;
        if (length == 0 || length > 255) {
            return Status::failure(ErrorCode::InvalidArgument, "Path contains an empty or oversized component");
        }
        const auto segment = path.substr(segment_start, length);
        if (segment == "." || segment == "..") {
            return Status::failure(ErrorCode::InvalidArgument, "Dot path components are not allowed");
        }
        for (std::size_t i = segment_start; i < end; ++i) {
            const auto ch = static_cast<unsigned char>(path[i]);
            if (ch < 0x20 || ch == 0x7f) {
                return Status::failure(ErrorCode::InvalidArgument, "Control characters are not allowed in paths");
            }
        }
        if (separator == std::string::npos) break;
        segment_start = separator + 1;
    }
    return Status::success();
}

} // namespace mtp_explorer
