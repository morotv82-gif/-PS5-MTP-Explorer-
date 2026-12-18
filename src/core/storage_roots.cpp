#include "mtp_explorer/storage_roots.hpp"

#include <unordered_set>

namespace mtp_explorer {
namespace {

bool valid_display_name(const std::string& value) {
    if (value.empty() || value.size() > 256) return false;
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
