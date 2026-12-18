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
    Status cleanup_pending_upload();

    MtpWireBrowser& browser_;
    uint32_t pending_upload_storage_id_{0};
    uint32_t pending_upload_object_handle_{0};
};

} // namespace mtp_explorer
