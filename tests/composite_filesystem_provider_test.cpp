#include "mtp_explorer/composite_filesystem_provider.hpp"

#include <cassert>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace mtp_explorer;

class StubReader final : public FileReader {
public:
    explicit StubReader(std::string value) : value_(std::move(value)) {}
    Status read(std::uint8_t* buffer, std::size_t capacity,
                std::size_t& bytes_read) override {
        const std::size_t remaining = value_.size() - offset_;
        bytes_read = remaining < capacity ? remaining : capacity;
        for (std::size_t i = 0; i < bytes_read; ++i)
            buffer[i] = static_cast<std::uint8_t>(value_[offset_ + i]);
        offset_ += bytes_read;
        return Status::success();
    }
private:
    std::string value_;
    std::size_t offset_{0};
};

class StubWriter final : public AtomicFileWriter {
public:
    Status begin(const std::string&, std::uint64_t size, bool) override {
        expected_ = size; begun_ = true; return Status::success();
    }
    Status write(const std::uint8_t* data, std::size_t size,
                 std::size_t& written) override {
        written = size;
        for (std::size_t i = 0; i < size; ++i) bytes_.push_back(data[i]);
        return Status::success();
    }
    Status commit() override {
        return begun_ && bytes_.size() == expected_
            ? Status::success()
            : Status::failure(ErrorCode::IoError, "stub writer size mismatch");
    }
    void abort() noexcept override { bytes_.clear(); begun_ = false; }
private:
    std::vector<std::uint8_t> bytes_;
    std::uint64_t expected_{0};
    bool begun_{false};
};

class StubProvider final : public FileSystemProvider {
public:
    explicit StubProvider(StorageRoot root, std::string content)
        : root_(std::move(root)), content_(std::move(content)) {}

    Status enumerate_roots(std::vector<StorageRoot>& roots) override {
        roots = {root_}; return Status::success();
    }
    Status list_directory(const std::string& root_id, const std::string&,
                          std::vector<FileEntry>& entries) override {
        if (root_id != root_.id)
            return Status::failure(ErrorCode::InvalidArgument, "wrong root");
        FileEntry entry{};
        entry.name = "item.txt";
        entry.path = "item.txt";
        entry.object_id = "1";
        entry.kind = EntryKind::File;
        entry.size_known = true;
        entry.size_bytes = content_.size();
        entry.readable = true;
        entry.writable = root_.writable;
        entries = {entry};
        return Status::success();
    }
    Status open_read(const std::string& root_id, const std::string&,
                     std::unique_ptr<FileReader>& reader) override {
        if (root_id != root_.id)
            return Status::failure(ErrorCode::InvalidArgument, "wrong root");
        reader.reset(new StubReader(content_));
        return Status::success();
    }
    Status create_atomic_writer(const std::string& root_id,
                               std::unique_ptr<AtomicFileWriter>& writer) override {
        if (root_id != root_.id)
            return Status::failure(ErrorCode::InvalidArgument, "wrong root");
        if (!root_.writable)
            return Status::failure(ErrorCode::PermissionDenied, "read only");
        writer.reset(new StubWriter());
        return Status::success();
    }
    Status create_directory(const std::string& root_id,
                            const std::string& relative_path) override {
        if (root_id != root_.id)
            return Status::failure(ErrorCode::InvalidArgument, "wrong root");
        if (!root_.writable)
            return Status::failure(ErrorCode::PermissionDenied, "read only");
        last_created_path = relative_path;
        return Status::success();
    }
    std::string last_created_path;
private:
    StorageRoot root_;
    std::string content_;
};

static std::string read_all(FileReader& reader) {
    std::uint8_t buffer[32]{};
    std::size_t count = 0;
    assert(reader.read(buffer, sizeof(buffer), count).ok());
    return std::string(reinterpret_cast<const char*>(buffer), count);
}

int main() {
    StubProvider phone({"123", "Phone Storage", StorageKind::Unknown, true}, "phone");
    StubProvider ps5({"internal", "Internal Data", StorageKind::Internal, true}, "console");

    CompositeFileSystemProvider composite;
    assert(composite.add_provider("phone", "ANDROID", phone).ok());
    assert(composite.add_provider("ps5", "PS5", ps5).ok());
    assert(composite.add_provider("phone", "DUPLICATE", ps5).code ==
           ErrorCode::InvalidArgument);
    assert(composite.add_provider("Bad Namespace", "BAD", ps5).code ==
           ErrorCode::InvalidArgument);

    std::vector<StorageRoot> roots;
    assert(composite.enumerate_roots(roots).ok());
    assert(roots.size() == 2);
    assert(roots[0].id == "phone:123");
    assert(roots[0].display_name == "ANDROID - Phone Storage");
    assert(roots[1].id == "ps5:internal");
    assert(roots[1].display_name == "PS5 - Internal Data");

    std::vector<FileEntry> entries;
    assert(composite.list_directory("phone:123", "", entries).ok());
    assert(entries.size() == 1 && entries[0].name == "item.txt");

    std::unique_ptr<FileReader> reader;
    assert(composite.open_read("ps5:internal", "item.txt", reader).ok());
    assert(read_all(*reader) == "console");
    reader.reset();

    std::unique_ptr<AtomicFileWriter> writer;
    assert(composite.create_atomic_writer("ps5:internal", writer).ok());
    assert(writer->begin("copy.txt", 3, false).ok());
    const std::uint8_t bytes[] = {'o','k','!'};
    std::size_t written = 0;
    assert(writer->write(bytes, sizeof(bytes), written).ok());
    assert(writer->commit().ok());

    assert(composite.create_directory("phone:123", "saved/nested").ok());
    assert(phone.last_created_path == "saved/nested");
    assert(composite.create_directory("ps5:internal", "games").ok());
    assert(ps5.last_created_path == "games");
    assert(composite.create_directory("unknown:root", "x").code ==
           ErrorCode::InvalidArgument);

    assert(composite.list_directory("unknown:root", "", entries).code ==
           ErrorCode::InvalidArgument);
    assert(composite.open_read("phone:", "item.txt", reader).code ==
           ErrorCode::InvalidArgument);
    return 0;
}
