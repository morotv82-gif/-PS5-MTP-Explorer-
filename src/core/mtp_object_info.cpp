#include "mtp_explorer/mtp_object_info.hpp"
#include <cstddef>
#include <cstdint>
#include <utility>
namespace mtp_explorer {
Status parse_mtp_object_handles(const std::uint8_t* data, std::size_t size,
                                std::vector<std::uint32_t>& handles) {
    constexpr std::uint32_t kMaxObjectHandles = 65536;
    if (data == nullptr || size < 4)
        return Status::failure(ErrorCode::InvalidArgument, "ObjectHandles dataset is empty or truncated");
    const std::uint32_t count = static_cast<std::uint32_t>(data[0]) |
        (static_cast<std::uint32_t>(data[1]) << 8) |
        (static_cast<std::uint32_t>(data[2]) << 16) |
        (static_cast<std::uint32_t>(data[3]) << 24);
    if (count > kMaxObjectHandles ||
        static_cast<std::size_t>(count) > (size - 4) / 4 ||
        size != 4 + static_cast<std::size_t>(count) * 4)
        return Status::failure(ErrorCode::ProtocolError, "Malformed MTP ObjectHandles dataset");
    std::vector<std::uint32_t> parsed;
    parsed.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t o = 4 + static_cast<std::size_t>(i) * 4;
        parsed.push_back(static_cast<std::uint32_t>(data[o]) |
            (static_cast<std::uint32_t>(data[o+1]) << 8) |
            (static_cast<std::uint32_t>(data[o+2]) << 16) |
            (static_cast<std::uint32_t>(data[o+3]) << 24));
    }
    handles = std::move(parsed);
    return Status::success();
}
} // namespace mtp_explorer
