#include "mtp_explorer/composite_filesystem_provider.hpp"

#include "mtp_explorer/storage_roots.hpp"

#include <utility>

namespace mtp_explorer {
namespace {

bool valid_namespace(const std::string& value) noexcept {
    if (value.empty()) return false;
    for (char ch : value) {
        const bool valid = (ch >= 'a' && ch <= 'z') ||
                           (ch >= '0' && ch <= '9') ||
                           ch == '-' || ch == '_';
        if (!valid) return false;
    }
    return true;
}

} // namespace

Status CompositeFileSystemProvider::add_provider(
    const std::string& namespace_id, const std::string& display_prefix,
    FileSystemProvider& provider) {
    if (!valid_namespace(namespace_id) || display_prefix.empty())
        return Status::failure(ErrorCode::InvalidArgument,
                               "Composite provider namespace and display prefix are required");
    for (const auto& binding : providers_) {
        if (binding.namespace_id == namespace_id)
            return Status::failure(ErrorCode::InvalidArgument,
                                   "Composite provider namespace is already registered");
    }
    providers_.push_back({namespace_id, display_prefix, &provider});
    return Status::success();
}

const CompositeFileSystemProvider::Binding*
CompositeFileSystemProvider::find_binding(
    const std::string& root_id, std::string& provider_root_id) const {
    const std::size_t separator = root_id.find(':');
    if (separator == std::string::npos || separator == 0 ||
        separator + 1 >= root_id.size())
        return nullptr;
    const std::string namespace_id = root_id.substr(0, separator);
    provider_root_id = root_id.substr(separator + 1);
    for (const auto& binding : providers_) {
        if (binding.namespace_id == namespace_id) return &binding;
    }
    return nullptr;
}

Status CompositeFileSystemProvider::enumerate_roots(
    std::vector<StorageRoot>& roots) {
    std::vector<StorageRoot> combined;
    for (const auto& binding : providers_) {
        std::vector<StorageRoot> provider_roots;
        Status status = binding.provider->enumerate_roots(provider_roots);
        if (!status.ok()) return status;
        combined.reserve(combined.size() + provider_roots.size());
        for (auto& root : provider_roots) {
            root.id = binding.namespace_id + ":" + root.id;
            root.display_name = binding.display_prefix + " - " + root.display_name;
            combined.push_back(std::move(root));
        }
    }
    Status valid = validate_storage_roots(combined);
    if (!valid.ok()) return valid;
    roots = std::move(combined);
    return Status::success();
}

Status CompositeFileSystemProvider::list_directory(
    const std::string& root_id, const std::string& relative_path,
    std::vector<FileEntry>& entries) {
    std::string provider_root_id;
    const Binding* binding = find_binding(root_id, provider_root_id);
    if (!binding)
        return Status::failure(ErrorCode::InvalidArgument,
                               "Unknown composite storage root");
    std::vector<FileEntry> next;
    Status status = binding->provider->list_directory(
        provider_root_id, relative_path, next);
    if (!status.ok()) return status;
    entries = std::move(next);
    return Status::success();
}

Status CompositeFileSystemProvider::open_read(
    const std::string& root_id, const std::string& relative_path,
    std::unique_ptr<FileReader>& reader) {
    reader.reset();
    std::string provider_root_id;
    const Binding* binding = find_binding(root_id, provider_root_id);
    if (!binding)
        return Status::failure(ErrorCode::InvalidArgument,
                               "Unknown composite storage root");
    return binding->provider->open_read(provider_root_id, relative_path, reader);
}

Status CompositeFileSystemProvider::create_atomic_writer(
    const std::string& root_id,
    std::unique_ptr<AtomicFileWriter>& writer) {
    writer.reset();
    std::string provider_root_id;
    const Binding* binding = find_binding(root_id, provider_root_id);
    if (!binding)
        return Status::failure(ErrorCode::InvalidArgument,
                               "Unknown composite storage root");
    return binding->provider->create_atomic_writer(provider_root_id, writer);
}

Status CompositeFileSystemProvider::create_directory(
    const std::string& root_id, const std::string& relative_path) {
    std::string provider_root_id;
    const Binding* binding = find_binding(root_id, provider_root_id);
    if (!binding)
        return Status::failure(ErrorCode::InvalidArgument,
                               "Unknown composite storage root");
    return binding->provider->create_directory(provider_root_id, relative_path);
}

} // namespace mtp_explorer
