#include "mtp_explorer/file_copy_service.hpp"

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

class MemoryWriter final : public AtomicFileWriter {
public:
    Status begin(const std::string& path, std::uint64_t size,
                 bool replace) override {
        began = true; path_ = path; expected_ = size; replace_ = replace;
        bytes_.clear(); return Status::success();
    }
    Status write(const std::uint8_t* data, std::size_t size,
                 std::size_t& written) override {
        bytes_.insert(bytes_.end(), data, data + size);
        written = size; return Status::success();
    }
    Status commit() override { committed = true; return Status::success(); }
    void abort() noexcept override { aborted = true; bytes_.clear(); }
    bool began{false}, committed{false}, aborted{false}, replace_{false};
    std::string path_;
    std::uint64_t expected_{0};
    std::vector<std::uint8_t> bytes_;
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
        auto value = std::make_unique<MemoryWriter>();
        last_writer = value.get();
        writer = std::move(value);
        return Status::success();
    }
    std::vector<std::uint8_t> data_;
    MemoryWriter* last_writer{nullptr};
};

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
    assert(destination.last_writer && destination.last_writer->committed);
    assert(destination.last_writer->bytes_ == bytes);
    assert(!destination.last_writer->replace_);

    assert(copy_file_between_roots(source, "root", "source.bin", entry,
        destination, "root", true, "backup", existing,
        CopyConflictPolicy::Skip, result).ok());
    assert(result.skipped);

    assert(copy_file_between_roots(source, "root", "source.bin", entry,
        destination, "root", true, "backup", existing,
        CopyConflictPolicy::Replace, result).ok());
    assert(destination.last_writer->replace_);

    assert(!copy_file_between_roots(source, "root", "../source.bin", entry,
        destination, "root", true, "", {}, CopyConflictPolicy::Skip,
        result).ok());
    assert(!copy_file_between_roots(source, "root", "source.bin", entry,
        destination, "root", false, "", {}, CopyConflictPolicy::Skip,
        result).ok());
    return 0;
}
