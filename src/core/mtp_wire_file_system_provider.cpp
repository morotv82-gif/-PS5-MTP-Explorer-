#include "mtp_explorer/mtp_wire_file_system_provider.hpp"

#include "mtp_explorer/safe_path.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace mtp_explorer {
namespace {
constexpr size_t kPageSize = 8;
constexpr size_t kPathLookupPageSize = 1;

Status convert_status(MtpWireStatus status) {
    if (status.ok()) return Status::success();
    switch (status.error) {
    case MtpWireError::InvalidArgument:
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP browser request");
    case MtpWireError::NotConnected:
        return Status::failure(ErrorCode::NotConnected, "MTP device is not connected");
    case MtpWireError::IoError:
        return Status::failure(ErrorCode::IoError, "MTP transport I/O failed");
    case MtpWireError::Cancelled:
        return Status::failure(ErrorCode::Cancelled, "MTP operation cancelled");
    case MtpWireError::OutputTooSmall:
        return Status::failure(ErrorCode::ProtocolError, "MTP result exceeds caller buffer capacity");
    case MtpWireError::MalformedDataset:
    case MtpWireError::ProtocolError:
    case MtpWireError::SinkError:
    case MtpWireError::SourceError:
        return Status::failure(ErrorCode::ProtocolError, "MTP device returned an invalid or incomplete response");
    case MtpWireError::None:
        break;
    }
    return Status::success();
}

bool parse_storage_id(const std::string& text, uint32_t& value) noexcept {
    if (text.empty()) return false;
    uint64_t parsed = 0;
    for (char ch : text) {
        if (ch < '0' || ch > '9') return false;
        parsed = parsed * 10 + static_cast<unsigned>(ch - '0');
        if (parsed > std::numeric_limits<uint32_t>::max()) return false;
    }
    value = static_cast<uint32_t>(parsed);
    return true;
}

std::string safe_display_name(const char* source, uint32_t id) {
    if (source && source[0]) {
        size_t length = 0;
        while (source[length] && length < 256) ++length;
        while (length && source[length] &&
               (static_cast<unsigned char>(source[length]) & 0xc0u) == 0x80u)
            --length;
        if (length && (static_cast<unsigned char>(source[length - 1]) & 0xc0u) == 0xc0u)
            --length;
        if (length) return std::string(source, length);
    }
    return "MTP Storage " + std::to_string(id);
}

class MtpWireObjectReader final : public FileReader {
public:
    explicit MtpWireObjectReader(MtpWireObjectRead state) noexcept : state_(state) {}
    ~MtpWireObjectReader() override { mtp_wire_object_read_abort(&state_); }

    Status read(std::uint8_t* buffer, std::size_t capacity,
                std::size_t& bytes_read) override {
        bytes_read = 0;
        if (eof_) return Status::success();
        MtpWireStatus status = mtp_wire_object_read(&state_, buffer, capacity, &bytes_read);
        if (!status.ok()) return convert_status(status);
        if (bytes_read == 0) {
            eof_ = true;
            return Status::success();
        }
        // Consume the MTP response immediately after the final payload bytes.
        // This keeps the session reusable even when the caller knows the size
        // and does not issue an additional EOF read.
        if (state_.remaining_bytes == 0) {
            status = mtp_wire_object_read_finish(&state_);
            if (!status.ok()) return convert_status(status);
            eof_ = true;
        }
        return Status::success();
    }

private:
    MtpWireObjectRead state_{};
    bool eof_{false};
};

Status find_and_enter(MtpWireBrowser& browser, const std::string& folder_name) {
    MtpWireBrowserEntry page[kPathLookupPageSize]{};
    for (size_t offset = 0; offset < browser.object_count; offset += kPathLookupPageSize) {
        size_t written = 0;
        MtpWireStatus status = mtp_wire_browser_get_page(
            &browser, offset, page, kPathLookupPageSize, &written);
        if (!status.ok()) return convert_status(status);
        for (size_t i = 0; i < written; ++i) {
            if (page[i].is_directory && folder_name == page[i].filename)
                return convert_status(mtp_wire_browser_enter_directory(&browser, page[i].handle));
        }
    }
    return Status::failure(ErrorCode::InvalidArgument, "MTP directory path does not exist");
}
}

Status MtpWireFileSystemProvider::enumerate_roots(std::vector<StorageRoot>& roots) {
    MtpWireStatus status = mtp_wire_browser_refresh_storages(&browser_);
    if (!status.ok()) return convert_status(status);
    std::vector<StorageRoot> next;
    next.reserve(browser_.storage_count);
    for (size_t i = 0; i < browser_.storage_count; ++i) {
        const uint32_t id = browser_.storage_ids[i];
        MtpWireStorageInfo info{};
        status = mtp_wire_get_storage_info(browser_.session, id, &browser_.dataset, &info);
        if (!status.ok()) return convert_status(status);
        const char* label = info.volume_identifier[0]
            ? info.volume_identifier : info.storage_description;
        next.push_back({std::to_string(id), safe_display_name(label, id),
                        StorageKind::Unknown, info.access_capability == 0});
    }
    roots = std::move(next);
    return Status::success();
}

Status MtpWireFileSystemProvider::list_directory(const std::string& root_id,
                                                  const std::string& relative_path,
                                                  std::vector<FileEntry>& entries) {
    uint32_t storage_id = 0;
    if (!parse_storage_id(root_id, storage_id))
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP storage identifier");
    if (!relative_path.empty()) {
        Status valid = validate_relative_path(relative_path);
        if (!valid.ok()) return valid;
    }

    MtpWireStatus status = mtp_wire_browser_open_storage(&browser_, storage_id);
    if (!status.ok()) return convert_status(status);

    size_t segment_start = 0;
    while (segment_start < relative_path.size()) {
        const size_t slash = relative_path.find('/', segment_start);
        const size_t end = slash == std::string::npos ? relative_path.size() : slash;
        const std::string segment = relative_path.substr(segment_start, end - segment_start);
        Status entered = find_and_enter(browser_, segment);
        if (!entered.ok()) return entered;
        segment_start = end + 1;
    }

    const bool writable = browser_.storage_info.access_capability == 0;
    std::vector<FileEntry> next;
    next.reserve(browser_.object_count);
    MtpWireBrowserEntry page[kPageSize]{};
    for (size_t offset = 0; offset < browser_.object_count; offset += kPageSize) {
        size_t written = 0;
        status = mtp_wire_browser_get_page(&browser_, offset, page, kPageSize, &written);
        if (!status.ok()) return convert_status(status);
        for (size_t i = 0; i < written; ++i) {
            FileEntry entry{};
            entry.name = page[i].filename;
            entry.path = relative_path.empty()
                ? entry.name : relative_path + "/" + entry.name;
            entry.object_id = std::to_string(page[i].handle);
            entry.kind = page[i].is_directory ? EntryKind::Directory : EntryKind::File;
            entry.size_bytes = page[i].size_bytes;
            entry.size_known = !page[i].is_directory;
            entry.readable = true;
            entry.writable = writable;
            next.push_back(std::move(entry));
        }
    }
    entries = std::move(next);
    return Status::success();
}

Status MtpWireFileSystemProvider::open_read(const std::string& root_id,
                                             const std::string& relative_path,
                                             std::unique_ptr<FileReader>& reader) {
    reader.reset();
    uint32_t storage_id = 0;
    if (!parse_storage_id(root_id, storage_id))
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP storage identifier");
    Status valid = validate_relative_path(relative_path);
    if (!valid.ok()) return valid;

    MtpWireStatus status = mtp_wire_browser_open_storage(&browser_, storage_id);
    if (!status.ok()) return convert_status(status);

    const size_t slash = relative_path.find_last_of('/');
    const std::string parent_path = slash == std::string::npos
        ? std::string{} : relative_path.substr(0, slash);
    const std::string filename = slash == std::string::npos
        ? relative_path : relative_path.substr(slash + 1);

    size_t segment_start = 0;
    while (segment_start < parent_path.size()) {
        const size_t next_slash = parent_path.find('/', segment_start);
        const size_t end = next_slash == std::string::npos
            ? parent_path.size() : next_slash;
        Status entered = find_and_enter(browser_,
            parent_path.substr(segment_start, end - segment_start));
        if (!entered.ok()) return entered;
        segment_start = end + 1;
    }

    MtpWireBrowserEntry entry[1]{};
    uint32_t object_handle = 0;
    bool found = false;
    for (size_t offset = 0; offset < browser_.object_count; ++offset) {
        size_t written = 0;
        status = mtp_wire_browser_get_page(&browser_, offset, entry, 1, &written);
        if (!status.ok()) return convert_status(status);
        if (written && filename == entry[0].filename) {
            if (entry[0].is_directory)
                return Status::failure(ErrorCode::InvalidArgument,
                                       "The requested MTP object is a directory");
            object_handle = entry[0].handle;
            found = true;
            break;
        }
    }
    if (!found)
        return Status::failure(ErrorCode::InvalidArgument, "MTP file does not exist");

    MtpWireObjectRead state{};
    status = mtp_wire_object_read_begin(browser_.session, object_handle, &state);
    if (!status.ok()) return convert_status(status);
    reader.reset(new MtpWireObjectReader(state));
    return Status::success();
}

Status MtpWireFileSystemProvider::create_atomic_writer(
    const std::string&, std::unique_ptr<AtomicFileWriter>& writer) {
    writer.reset();
    return Status::failure(ErrorCode::NotImplemented,
                           "MTP atomic upload writer is not connected to this provider yet");
}

} // namespace mtp_explorer
