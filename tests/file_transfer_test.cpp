#include "mtp_explorer/file_transfer.hpp"
#include "mtp_explorer/safe_path.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

using namespace mtp_explorer;

class MemoryReader final : public FileReader {
public:
    explicit MemoryReader(std::string bytes, std::size_t chunk = 7)
        : data(bytes.begin(), bytes.end()), max_chunk(chunk) {}
    Status read(std::uint8_t* out, std::size_t capacity, std::size_t& count) override {
        if (fail_read) return Status::failure(ErrorCode::IoError, "injected source read failure");
        count = std::min({capacity, max_chunk, data.size() - offset});
        std::copy_n(data.data() + offset, count, out);
        offset += count;
        return Status::success();
    }
    std::vector<std::uint8_t> data;
    std::size_t offset{0};
    std::size_t max_chunk;
    bool fail_read{false};
};

class MemoryWriter final : public AtomicFileWriter {
public:
    Status begin(const std::string& path, std::uint64_t size, bool replace) override {
        if (fail_begin) return Status::failure(ErrorCode::IoError, "injected begin failure");
        target = path; expected = size; replace_existing = replace; begun = true;
        temporary.clear(); committed = false; aborted = false;
        return Status::success();
    }
    Status write(const std::uint8_t* data, std::size_t size, std::size_t& count) override {
        if (fail_write) return Status::failure(ErrorCode::IoError, "injected destination write failure");
        count = std::min(size, max_chunk);
        temporary.insert(temporary.end(), data, data + count);
        return Status::success();
    }
    Status commit() override {
        if (fail_commit) return Status::failure(ErrorCode::IoError, "injected commit failure");
        if (temporary.size() != expected) return Status::failure(ErrorCode::IoError, "size mismatch");
        committed = true;
        if (warn_commit)
            return Status::completed_with_warning("published; durability warning");
        return Status::success();
    }
    void abort() noexcept override { temporary.clear(); aborted = true; }
    std::string target;
    std::uint64_t expected{0};
    bool replace_existing{false}, begun{false}, committed{false}, aborted{false};
    bool fail_begin{false}, fail_write{false}, fail_commit{false}, warn_commit{false};
    std::size_t max_chunk{5};
    std::vector<std::uint8_t> temporary;
};

static bool cancel_now(void*) { return true; }
static bool cancel_when_ready(void* context) {
    return *static_cast<bool*>(context);
}
static void cancel_after_progress(void* context, std::uint64_t transferred,
                                  std::uint64_t total) {
    if (transferred == total) *static_cast<bool*>(context) = true;
}

int main() {
    assert(validate_relative_path("games/save data/file.bin").ok());
    assert(!validate_relative_path("../escape").ok());
    assert(!validate_relative_path("a/../b").ok());
    assert(!validate_relative_path("/absolute").ok());
    assert(!validate_relative_path("C:/drive").ok());
    assert(!validate_relative_path("a//b").ok());
    assert(!validate_relative_path("a\\b").ok());
    assert(!validate_relative_path(std::string("bad\x01name", 8)).ok());
    assert(!validate_relative_path(std::string("\xc0\xaf", 2)).ok());

    {
        MemoryReader reader("payload");
        MemoryWriter writer;
        writer.fail_begin = true;
        const auto result = copy_stream(reader, writer, "backup/data.bin", 7, false);
        assert(!result.ok());
        assert(!writer.begun && !writer.aborted && !writer.committed);
    }
    {
        MemoryReader reader("payload");
        reader.fail_read = true;
        MemoryWriter writer;
        const auto result = copy_stream(reader, writer, "backup/data.bin", 7, false);
        assert(result.code == ErrorCode::IoError);
        assert(writer.begun && writer.aborted && !writer.committed);
    }
    {
        MemoryReader reader("payload");
        MemoryWriter writer;
        writer.fail_write = true;
        const auto result = copy_stream(reader, writer, "backup/data.bin", 7, false);
        assert(result.code == ErrorCode::IoError);
        assert(writer.begun && writer.aborted && !writer.committed);
    }
    {
        MemoryReader reader("payload");
        MemoryWriter writer;
        writer.fail_commit = true;
        const auto result = copy_stream(reader, writer, "backup/data.bin", 7, false);
        assert(result.code == ErrorCode::IoError);
        assert(writer.begun && writer.aborted && !writer.committed);
    }
    {
        MemoryReader reader(std::string(35000, 'x'));
        MemoryWriter writer;
        const Status result = copy_stream(reader, writer, "backup/data.bin", 35000, false);
        assert(result.ok());
        assert(writer.committed && !writer.aborted);
        assert(result.side_effect_committed);
        assert(writer.temporary.size() == 35000);
    }
    {
        MemoryReader reader("payload");
        MemoryWriter writer;
        writer.warn_commit = true;
        const Status result = copy_stream(reader, writer, "backup/data.bin", 7, false);
        assert(result.ok());
        assert(result.code == ErrorCode::CompletedWithWarning);
        assert(result.message == "published; durability warning");
        assert(result.side_effect_committed);
        assert(writer.committed && !writer.aborted);
    }
    {
        MemoryReader reader("payload");
        MemoryWriter writer;
        const auto result = copy_stream(reader, writer, "backup/data.bin", 7, false,
                                        cancel_now, nullptr);
        assert(result.code == ErrorCode::Cancelled);
        assert(writer.aborted && !writer.committed);
    }
    {
        MemoryReader reader("payload");
        MemoryWriter writer;
        bool cancelled = false;
        const auto result = copy_stream(reader, writer, "backup/data.bin", 7, false,
                                        cancel_when_ready, &cancelled,
                                        cancel_after_progress, &cancelled);
        assert(result.code == ErrorCode::Cancelled);
        assert(writer.aborted && !writer.committed);
    }
    {
        MemoryReader reader("short");
        MemoryWriter writer;
        const auto result = copy_stream(reader, writer, "backup/data.bin", 20, false);
        assert(!result.ok());
        assert(writer.aborted && !writer.committed);
    }
    {
        MemoryReader reader("too much");
        MemoryWriter writer;
        const auto result = copy_stream(reader, writer, "backup/data.bin", 3, false);
        assert(!result.ok());
        assert(writer.aborted && !writer.committed);
    }
    {
        // Empty files are valid transfers: the writer must still publish an
        // empty destination after the source confirms EOF.
        MemoryReader reader("");
        MemoryWriter writer;
        const Status result = copy_stream(reader, writer, "backup/empty.bin", 0, false);
        assert(result.ok() && result.side_effect_committed);
        assert(writer.begun && writer.committed && !writer.aborted);
        assert(writer.temporary.empty());
    }
    {
        MemoryReader reader("ok");
        MemoryWriter writer;
        assert(copy_stream(reader, writer, "backup/data.bin", 2, true).ok());
        assert(writer.replace_existing);
    }
    {
        MemoryReader reader("ignored");
        MemoryWriter writer;
        const auto result = copy_stream(reader, writer, "../outside", 7, false);
        assert(result.code == ErrorCode::InvalidArgument);
        assert(!writer.begun);
    }
}
