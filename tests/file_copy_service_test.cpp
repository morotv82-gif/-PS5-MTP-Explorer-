#include "mtp_explorer/file_copy_service.hpp"
#include "mtp_explorer/transfer_manager.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace mtp_explorer;

class MemoryReader final : public FileReader {
public:
    explicit MemoryReader(std::vector<std::uint8_t> data) : data_(std::move(data)) {}
    Status read(std::uint8_t* buffer, std::size_t capacity,
                std::size_t& bytes_read) override {
        const std::size_t count = std::min(capacity, data_.size() - offset_);
        if (count) std::memcpy(buffer, data_.data() + offset_, count);
        offset_ += count;
        bytes_read = count;
        return Status::success();
    }
private:
    std::vector<std::uint8_t> data_;
    std::size_t offset_{0};
};

struct WriterState {
    bool began{false}, committed{false}, aborted{false}, replace{false};
    std::string path;
    std::uint64_t expected{0};
    std::vector<std::uint8_t> bytes;
};

class MemoryWriter final : public AtomicFileWriter {
public:
    explicit MemoryWriter(WriterState& state) : state_(state) {}
    Status begin(const std::string& path, std::uint64_t size,
                 bool replace) override {
        state_.began = true; state_.path = path; state_.expected = size; state_.replace = replace;
        state_.bytes.clear(); return Status::success();
    }
    Status write(const std::uint8_t* data, std::size_t size,
                 std::size_t& written) override {
        state_.bytes.insert(state_.bytes.end(), data, data + size);
        written = size; return Status::success();
    }
    Status commit() override { state_.committed = true; return Status::success(); }
    void abort() noexcept override { state_.aborted = true; state_.bytes.clear(); }
private:
    WriterState& state_;
};

class FakeProvider final : public FileSystemProvider {
public:
    explicit FakeProvider(std::vector<std::uint8_t> data = {})
        : data_(std::move(data)) {}
    Status enumerate_roots(std::vector<StorageRoot>& roots) override {
        roots = {{"root", "Root", StorageKind::Internal, true}};
        return Status::success();
    }
    Status list_directory(const std::string&, const std::string&,
                          std::vector<FileEntry>& entries) override {
        entries.clear(); return Status::success();
    }
    Status open_read(const std::string& root, const std::string& path,
                     std::unique_ptr<FileReader>& reader) override {
        if (root != "root" || path != "source.bin")
            return Status::failure(ErrorCode::InvalidArgument, "unexpected source");
        reader = std::make_unique<MemoryReader>(data_);
        return Status::success();
    }
    Status create_atomic_writer(const std::string& root,
                               std::unique_ptr<AtomicFileWriter>& writer) override {
        if (root != "root")
            return Status::failure(ErrorCode::InvalidArgument, "unexpected destination");
        auto value = std::make_unique<MemoryWriter>(writer_state);
        writer = std::move(value);
        return Status::success();
    }
    std::vector<std::uint8_t> data_;
    WriterState writer_state;
};

struct Clock {
    std::uint64_t now{100};
};
static std::uint64_t tick(void* opaque) {
    return ++static_cast<Clock*>(opaque)->now;
}

int main() {
    const std::vector<std::uint8_t> bytes(35000, 0x5a);
    FakeProvider source(bytes), destination;
    FileEntry entry{"copy.bin", "", "object-1", EntryKind::File,
                    bytes.size(), true, true, false};
    FileCopyResult result;
    const std::vector<std::string> existing{"backup/copy.bin"};

    assert(copy_file_between_roots(source, "root", "source.bin", entry,
        destination, "root", true, "backup", existing,
        CopyConflictPolicy::Rename, result).ok());
    assert(!result.skipped);
    assert(result.destination_relative_path == "backup/copy (1).bin");
    assert(destination.writer_state.committed);
    assert(destination.writer_state.bytes == bytes);
    assert(!destination.writer_state.replace);

    FileCopyTaskContext task{};
    task.source_provider = &source;
    task.source_root_id = "root";
    task.source_relative_path = "source.bin";
    task.source_entry = entry;
    task.destination_provider = &destination;
    task.destination_root_id = "root";
    task.destination_root_writable = true;
    task.destination_directory = "queued";
    task.conflict_policy = CopyConflictPolicy::Rename;
    Clock clock{};
    TransferManager manager(tick, &clock);
    TransferId copy_id = 0;
    assert(manager.enqueue("root:/source.bin", "root:/queued/copy.bin",
                           bytes.size(), execute_file_copy_task, &task,
                           copy_id).ok());
    TransferId executed = 0;
    assert(manager.run_next(executed).ok());
    assert(executed == copy_id);
    assert(task.result.destination_relative_path == "queued/copy.bin");
    assert(manager.queue().find(copy_id)->job.state() == TransferState::Completed);
    assert(manager.queue().find(copy_id)->job.transferred_bytes() == bytes.size());

    assert(copy_file_between_roots(source, "root", "source.bin", entry,
        destination, "root", true, "backup", existing,
        CopyConflictPolicy::Skip, result).ok());
    assert(result.skipped);

    assert(copy_file_between_roots(source, "root", "source.bin", entry,
        destination, "root", true, "backup", existing,
        CopyConflictPolicy::Replace, result).ok());
    assert(destination.writer_state.replace);

    assert(!copy_file_between_roots(source, "root", "copy.bin", entry,
        source, "root", true, "", {}, CopyConflictPolicy::Replace,
        result).ok());

    assert(!copy_file_between_roots(source, "root", "../source.bin", entry,
        destination, "root", true, "", {}, CopyConflictPolicy::Skip,
        result).ok());
    assert(!copy_file_between_roots(source, "root", "source.bin", entry,
        destination, "root", false, "", {}, CopyConflictPolicy::Skip,
        result).ok());

    // Source metadata is not trusted as proof of the actual byte count.
    // A short source must abort the staged destination instead of publishing it.
    FakeProvider short_source(bytes), short_destination;
    FileEntry short_entry = entry;
    short_entry.size_bytes = bytes.size() + 1;
    const Status short_result = copy_file_between_roots(
        short_source, "root", "source.bin", short_entry,
        short_destination, "root", true, "", {}, CopyConflictPolicy::Rename,
        result);
    assert(!short_result.ok());
    assert(short_result.code == ErrorCode::IoError);
    assert(short_destination.writer_state.aborted);
    assert(!short_destination.writer_state.committed);

    // A source larger than its advertised metadata must also be rejected;
    // the extra-byte probe happens before AtomicFileWriter::commit().
    FakeProvider oversized_source(bytes), oversized_destination;
    FileEntry oversized_entry = entry;
    oversized_entry.size_bytes = bytes.size() - 1;
    const Status oversized_result = copy_file_between_roots(
        oversized_source, "root", "source.bin", oversized_entry,
        oversized_destination, "root", true, "", {}, CopyConflictPolicy::Rename,
        result);
    assert(!oversized_result.ok());
    assert(oversized_result.code == ErrorCode::IoError);
    assert(oversized_destination.writer_state.aborted);
    assert(!oversized_destination.writer_state.committed);

    // Provider-neutral copy must reject directories before opening a reader.
    FileEntry directory_entry = entry;
    directory_entry.kind = EntryKind::Directory;
    assert(!copy_file_between_roots(source, "root", "source.bin", directory_entry,
        destination, "root", true, "", {}, CopyConflictPolicy::Rename,
        result).ok());

    // Do not rely solely on provider-specific open_read failures for access control.
    FileEntry unreadable_entry = entry;
    unreadable_entry.readable = false;
    const Status unreadable_status = copy_file_between_roots(
        source, "root", "source.bin", unreadable_entry,
        destination, "root", true, "", {}, CopyConflictPolicy::Rename,
        result);
    assert(!unreadable_status.ok());
    assert(unreadable_status.code == ErrorCode::PermissionDenied);
    return 0;
}
