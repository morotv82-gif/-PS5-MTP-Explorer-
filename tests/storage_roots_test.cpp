#include "mtp_explorer/storage_roots.hpp"

#include <cassert>

using namespace mtp_explorer;

int main() {
    const std::vector<StorageRoot> valid{
        {"root-internal", "Console Storage", StorageKind::Internal, true},
        {"usb:volume-1", "USB Drive", StorageKind::External, true},
        {"mtp-device-storage-2", "Phone Storage", StorageKind::Unknown, false}
    };
    assert(validate_storage_roots(valid).ok());
    assert(validate_storage_roots({}).ok());

    assert(!validate_storage_roots({
        {"same", "Internal", StorageKind::Internal, true},
        {"same", "External", StorageKind::External, true}
    }).ok());
    assert(!validate_storage_roots({
        {"", "Storage", StorageKind::Internal, true}
    }).ok());
    assert(!validate_storage_roots({
        {"id", "", StorageKind::Internal, true}
    }).ok());
    assert(!validate_storage_roots({
        {"id", "Bad\nName", StorageKind::Internal, true}
    }).ok());
    assert(!validate_storage_roots({
        {"id", "Storage", static_cast<StorageKind>(99), true}
    }).ok());

    std::vector<StorageRoot> too_many;
    for (int i = 0; i < 65; ++i) {
        too_many.push_back({"root-" + std::to_string(i), "Storage",
                            StorageKind::Unknown, false});
    }
    assert(!validate_storage_roots(too_many).ok());
    return 0;
}
