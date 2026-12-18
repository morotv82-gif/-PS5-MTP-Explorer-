#pragma once

#include "mtp_explorer/filesystem_provider.hpp"

namespace mtp_explorer {

// Combines independent storage providers while keeping each provider's opaque
// root IDs isolated. Providers are non-owning and must outlive this object.
class CompositeFileSystemProvider final : public FileSystemProvider {
public:
    Status add_provider(const std::string& namespace_id,
                        const std::string& display_prefix,
                        FileSystemProvider& provider);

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
    struct Binding {
        std::string namespace_id;
        std::string display_prefix;
        FileSystemProvider* provider{nullptr};
    };

    const Binding* find_binding(const std::string& root_id,
                                std::string& provider_root_id) const;
    std::vector<Binding> providers_;
};

} // namespace mtp_explorer
