#pragma once

#include "mtp_explorer/filesystem_provider.hpp"

#include <memory>
#include <vector>

namespace mtp_explorer {

// A root is supplied only after the platform layer has opened and verified it.
// The provider duplicates root_directory_fd and never exposes a raw mount path.
struct PosixStorageRootConfig {
    std::string id;
    std::string display_name;
    StorageKind kind{StorageKind::Unknown};
    bool writable{false};
    int root_directory_fd{-1};
};

// Optional syscall overrides make post-publication failure paths testable. The
// context must outlive the provider; null callbacks use native POSIX calls.
struct PosixFileSystemOperations {
    void* context{nullptr};
    int (*fsync_fn)(void* context, int fd){nullptr};
    int (*unlinkat_fn)(void* context, int directory_fd,
                       const char* path, int flags){nullptr};
};

class PosixFileSystemProvider final : public FileSystemProvider {
public:
    static Status create(const std::vector<PosixStorageRootConfig>& configs,
                         std::unique_ptr<PosixFileSystemProvider>& provider,
                         const PosixFileSystemOperations* operations = nullptr);
    ~PosixFileSystemProvider() override;

    PosixFileSystemProvider(const PosixFileSystemProvider&) = delete;
    PosixFileSystemProvider& operator=(const PosixFileSystemProvider&) = delete;

    Status enumerate_roots(std::vector<StorageRoot>& roots) override;
    Status list_directory(const std::string& root_id,
                          const std::string& relative_path,
                          std::vector<FileEntry>& entries) override;
    Status open_read(const std::string& root_id,
                     const std::string& relative_path,
                     std::unique_ptr<FileReader>& reader) override;
    Status create_atomic_writer(const std::string& root_id,
                                std::unique_ptr<AtomicFileWriter>& writer) override;
    Status create_directory(const std::string& root_id,
                            const std::string& relative_path) override;

private:
    struct Root {
        StorageRoot info;
        int fd{-1};
    };

    PosixFileSystemProvider() = default;
    const Root* find_root(const std::string& root_id) const noexcept;
    std::vector<Root> roots_;
    PosixFileSystemOperations operations_{};
};

} // namespace mtp_explorer
