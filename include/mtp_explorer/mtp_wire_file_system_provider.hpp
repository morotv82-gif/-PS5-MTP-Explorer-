#pragma once

#include "mtp_explorer/filesystem_provider.hpp"
#include "mtp_explorer/mtp_wire_browser.hpp"

namespace mtp_explorer {

// STL-facing adapter that lets the existing FileBrowserModel consume the
// allocation-free MTP wire browser. One provider instance owns no transport
// memory; the referenced browser and its caller-owned buffers must outlive it.
class MtpWireFileSystemProvider final : public FileSystemProvider {
public:
    explicit MtpWireFileSystemProvider(MtpWireBrowser& browser) noexcept
        : browser_(browser) {}

    Status enumerate_roots(std::vector<StorageRoot>& roots) override;
    Status list_directory(const std::string& root_id,
                          const std::string& relative_path,
                          std::vector<FileEntry>& entries) override;
    Status open_read(const std::string& root_id,
                     const std::string& relative_path,
                     std::unique_ptr<FileReader>& reader) override;
    Status create_atomic_writer(const std::string& root_id,
                                std::unique_ptr<AtomicFileWriter>& writer) override;

private:
    MtpWireBrowser& browser_;
};

} // namespace mtp_explorer
