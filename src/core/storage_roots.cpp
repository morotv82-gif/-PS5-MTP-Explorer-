#include "mtp_explorer/storage_roots.hpp"

#include <cstdint>
#include <unordered_set>

namespace mtp_explorer {
namespace {

bool valid_utf8(const std::string& value) {
    std::size_t i = 0;
    while (i < value.size()) {
        const auto lead = static_cast<unsigned char>(value[i]);
        if (lead <= 0x7f) { ++i; continue; }
        std::uint32_t code = 0;
        std::size_t count = 0;
        if (lead >= 0xc2 && lead <= 0xdf) { code = lead & 0x1f; count = 1; }
        else if (lead >= 0xe0 && lead <= 0xef) { code = lead & 0x0f; count = 2; }
        else if (lead >= 0xf0 && lead <= 0xf4) { code = lead & 0x07; count = 3; }
        else return false;
        if (i + count >= value.size()) return false;
        for (std::size_t j = 1; j <= count; ++j) {
            const auto next = static_cast<unsigned char>(value[i + j]);
            if ((next & 0xc0) != 0x80) return false;
            code = (code << 6) | (next & 0x3f);
        }
        if ((count == 2 && code < 0x800) ||
            (count == 3 && code < 0x10000) ||
            (code >= 0xd800 && code <= 0xdfff) || code > 0x10ffff) return false;
        i += count + 1;
    }
    return true;
}

bool valid_display_name(const std::string& value) {
    if (value.empty() || value.size() > 256 || !valid_utf8(value)) return false;
    for (unsigned char ch : value) {
        if (ch < 0x20 || ch == 0x7f) return false;
    }
    return true;
}

bool valid_opaque_id(const std::string& value) {
    if (value.empty() || value.size() > 256) return false;
    for (unsigned char ch : value) {
        if (ch < 0x20 || ch == 0x7f) return false;
    }
    return true;
}

bool valid_kind(StorageKind kind) {
    switch (kind) {
    case StorageKind::Internal:
    case StorageKind::External:
    case StorageKind::Unknown:
        return true;
    }
    return false;
}

} // namespace

Status validate_storage_roots(const std::vector<StorageRoot>& roots) {
    if (roots.size() > 64) {
        return Status::failure(ErrorCode::ProtocolError,
                               "Provider returned too many storage roots");
    }

    std::unordered_set<std::string> ids;
    ids.reserve(roots.size());
    for (const auto& root : roots) {
        if (!valid_opaque_id(root.id) || !valid_display_name(root.display_name) ||
            !valid_kind(root.kind)) {
            return Status::failure(ErrorCode::ProtocolError,
                                   "Provider returned an invalid storage root");
        }
        if (!ids.insert(root.id).second) {
            return Status::failure(ErrorCode::ProtocolError,
                                   "Provider returned duplicate storage root IDs");
        }
    }
    return Status::success();
}

} // namespace mtp_explorer
