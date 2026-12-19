#pragma once

#include "mtp_explorer/filesystem_provider.hpp"

#include <string>
#include <vector>

namespace mtp_explorer {

// POSIX provider rooted at explicitly registered, trusted directories.
// Root paths are supplied by the platform layer; no PS5 storage path is
// guessed or hard-coded here. All item paths exposed by the provider are
// relative to the selected root.
class PosixFileSystemProvider final : public FileSystemProvider {
public:
    PosixFileSystemProvider() = default;
    ~PosixFileSystemProvider() override;

    PosixFileSystemProvider(const PosixFileSystemProvider&) = delete;
    PosixFileSystemProvider& operator=(const PosixFileSystemProvider&) = delete;

    Status add_root(const std::string& id, const std::string& display_name,
                    StorageKind kind, const std::string& trusted_absolute_path,
                    bool writable);

    Status enumerate_roots(std::vector<StorageRoot>& roots) override;
    Status list_directory(const std::string& root_id,
                          const std::string& relative_path,
                          std::vector<FileEntry>& entries) override;
    Status open_read(const std::string& root_id,
                     const std::string& relative_path,
                     std::unique_ptr<FileReader>& reader) override;
    Status create_atomic_writer(
        const std::string& root_id,
        std::unique_ptr<AtomicFileWriter>& writer) override;

private:
    struct Root {
        std::string id;
        std::string display_name;
        StorageKind kind{StorageKind::Unknown};
        bool writable{false};
        int directory_fd{-1};
    };

    const Root* find_root(const std::string& id) const noexcept;
    std::vector<Root> roots_;
};

}  // namespace mtp_explorer
