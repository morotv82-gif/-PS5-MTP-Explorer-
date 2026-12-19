#pragma once

#include "mtp_explorer/file_entry.hpp"
#include "mtp_explorer/file_transfer.hpp"
#include "mtp_explorer/result.hpp"

#include <memory>
#include <string>
#include <vector>

namespace mtp_explorer {

enum class StorageKind {
    Internal,
    External,
    Unknown
};

struct StorageRoot {
    std::string id;          // Opaque provider-owned identifier, never a raw path.
    std::string display_name;
    StorageKind kind{StorageKind::Unknown};
    bool writable{false};
};

// Platform adapter contract for PS5-visible storage. Every path is relative to
// the selected root. Implementations must enforce root confinement after
// filesystem resolution, not merely trust lexical path validation.
class FileSystemProvider {
public:
    virtual ~FileSystemProvider() = default;

    virtual Status enumerate_roots(std::vector<StorageRoot>& roots) = 0;
    virtual Status list_directory(const std::string& root_id,
                                  const std::string& relative_path,
                                  std::vector<FileEntry>& entries) = 0;
    virtual Status open_read(const std::string& root_id,
                             const std::string& relative_path,
                             std::unique_ptr<FileReader>& reader) = 0;
    virtual Status create_atomic_writer(
        const std::string& root_id,
        std::unique_ptr<AtomicFileWriter>& writer) = 0;

    // Creates a directory beneath the selected opaque root. Existing
    // directories are accepted; files and symlinks are conflicts.
    virtual Status create_directory(const std::string& root_id,
                                    const std::string& relative_path) {
        (void)root_id;
        (void)relative_path;
        return Status::failure(ErrorCode::NotImplemented,
                               "Directory creation is not supported by this provider");
    }
};

} // namespace mtp_explorer
