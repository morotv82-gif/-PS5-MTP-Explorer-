#pragma once

#include <cstdint>
#include <string>

namespace mtp_explorer {

enum class EntryKind {
    File,
    Directory,
    Unknown
};

// A provider-neutral description of an item exposed by a device or storage backend.
// object_id is opaque: callers must not assume it is a filesystem path.
struct FileEntry {
    std::string name;
    std::string path;
    std::string object_id;
    EntryKind kind{EntryKind::Unknown};
    std::uint64_t size_bytes{0};
    bool size_known{false};
    bool readable{false};
    bool writable{false};
};

} // namespace mtp_explorer
