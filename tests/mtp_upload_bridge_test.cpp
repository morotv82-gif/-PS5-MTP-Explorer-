#include "mtp_explorer/mtp_file_transfer.hpp"
#include "mtp_explorer/transfer_manager.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <vector>
#include <utility>

using namespace mtp_explorer;

struct FakeUsb {
    std::vector<std::uint8_t> incoming;
    std::size_t read_offset{0};
    std::vector<std::uint8_t> outgoing;
};

static Status write_usb(void* p, const std::uint8_t* data, std::size_t size,
                        std::size_t& done) {
    auto& usb = *static_cast<FakeUsb*>(p);
    done = std::min<std::size_t>(size, 7);
    usb.outgoing.insert(usb.outgoing.end(), data, data + done);
    return Status::success();
}
static Status read_usb(void* p, std::uint8_t* data, std::size_t size,
                       std::size_t& done) {
    auto& usb = *static_cast<FakeUsb*>(p);
    if (usb.read_offset == usb.incoming.size()) {
        done = 0;
        return Status::failure(ErrorCode::IoError, "fake USB input exhausted");
    }
    done = std::min<std::size_t>({size, 5, usb.incoming.size() - usb.read_offset});
    std::copy_n(usb.incoming.data() + usb.read_offset, done, data);
    usb.read_offset += done;
    return Status::success();
}
static void append_response(FakeUsb& usb, std::uint32_t tx,
                            const std::vector<std::uint32_t>& params = {}) {
    const auto length = static_cast<std::uint32_t>(12 + params.size() * 4);
    const std::array<std::uint8_t, 12> header{
        static_cast<std::uint8_t>(length), static_cast<std::uint8_t>(length >> 8),
        static_cast<std::uint8_t>(length >> 16), static_cast<std::uint8_t>(length >> 24),
        3, 0, 1, 0x20, static_cast<std::uint8_t>(tx),
        static_cast<std::uint8_t>(tx >> 8), static_cast<std::uint8_t>(tx >> 16),
        static_cast<std::uint8_t>(tx >> 24)};
    usb.incoming.insert(usb.incoming.end(), header.begin(), header.end());
    for (const auto value : params) {
        for (unsigned i = 0; i < 4; ++i)
            usb.incoming.push_back(static_cast<std::uint8_t>(value >> (i * 8)));
    }
}

struct Reader final : FileReader {
    explicit Reader(std::vector<std::uint8_t> data, std::size_t max_chunk = 17)
        : bytes(std::move(data)), chunk_limit(max_chunk) {}
    Status read(std::uint8_t* out, std::size_t capacity, std::size_t& count) override {
        if (fail) return Status::failure(ErrorCode::IoError, "injected source failure");
        const auto left = bytes.size() - offset;
        count = std::min({capacity, chunk_limit, left});
        if (count != 0) std::copy_n(bytes.data() + offset, count, out);
        offset += count;
        return Status::success();
    }
    std::vector<std::uint8_t> bytes;
    std::size_t chunk_limit;
    std::size_t offset{0};
    bool fail{false};
};
static bool cancel_now(void*) { return true; }

static MtpSession make_session(FakeUsb& usb) {
    MtpTransport transport{&usb, write_usb, read_usb};
    return MtpSession(transport);
}

int main() {
    const std::vector<std::uint8_t> payload(33001, 0x6d);
    const MtpObjectInfoUpload metadata{"backup.bin", payload.size(), 0x10001, 0,
                                       kMtpFormatUndefined};

    // Successful wrapper upload: short source reads and short USB writes are handled.
    FakeUsb success_usb;
    append_response(success_usb, 0);                    // OpenSession
    append_response(success_usb, 1, {0x10001, 0, 0x77}); // SendObjectInfo
    append_response(success_usb, 2);                    // SendObject
    auto success_session = make_session(success_usb);
    assert(success_session.open().ok());
    Reader success_reader(payload, 113);
    std::uint32_t handle = 0;
    std::uint64_t last_progress = 0;
    auto progress = [](void* p, std::uint64_t done, std::uint64_t) {
        *static_cast<std::uint64_t*>(p) = done;
    };
    const Status upload_result = upload_file_to_mtp(
        success_session, success_reader, metadata, handle,
        nullptr, nullptr, progress, &last_progress);
    assert(upload_result.ok() && upload_result.side_effect_committed);
    assert(handle == 0x77);
    assert(success_reader.offset == payload.size());
    assert(last_progress == payload.size());
    assert(!success_session.is_poisoned());

    // Cancellation after SendObject starts abandons the MTP stream safely.
    FakeUsb cancel_usb;
    append_response(cancel_usb, 0);
    append_response(cancel_usb, 1, {0x10001, 0, 0x78});
    auto cancel_session = make_session(cancel_usb);
    assert(cancel_session.open().ok());
    Reader cancel_reader(payload);
    handle = 123;
    const auto cancelled = upload_file_to_mtp(cancel_session, cancel_reader, metadata,
                                               handle, cancel_now, nullptr);
    assert(cancelled.code == ErrorCode::Cancelled);
    // SendObjectInfo already created a remote placeholder before cancellation.
    assert(handle == 0x78);
    assert(cancelled.side_effect_committed);
    assert(cancel_session.is_poisoned());

    // A mismatched SendObjectInfo tuple must not consume the source.
    FakeUsb mismatch_usb;
    append_response(mismatch_usb, 0);
    append_response(mismatch_usb, 1, {0x9999, 0, 0x79});
    auto mismatch_session = make_session(mismatch_usb);
    assert(mismatch_session.open().ok());
    Reader mismatch_reader(payload);
    handle = 456;
    const auto mismatch = upload_file_to_mtp(mismatch_session, mismatch_reader,
                                              metadata, handle);
    assert(!mismatch.ok());
    assert(handle == 0);
    assert(mismatch_reader.offset == 0);
    assert(mismatch_session.is_poisoned());

    // A source failure after metadata creation must fail and invalidate the session.
    FakeUsb source_error_usb;
    append_response(source_error_usb, 0);
    append_response(source_error_usb, 1, {0x10001, 0, 0x7a});
    auto source_error_session = make_session(source_error_usb);
    assert(source_error_session.open().ok());
    Reader source_error_reader(payload);
    source_error_reader.fail = true;
    handle = 789;
    const auto source_error = upload_file_to_mtp(source_error_session, source_error_reader,
                                                  metadata, handle);
    assert(!source_error.ok());
    // Preserve the remote placeholder handle so recovery can journal it.
    assert(handle == 0x7a);
    assert(source_error.side_effect_committed);
    assert(source_error_session.is_poisoned());

    // Zero-byte files are valid MTP objects and require no source reads.
    FakeUsb empty_usb;
    append_response(empty_usb, 0);
    append_response(empty_usb, 1, {0x10001, 0, 0x7b});
    append_response(empty_usb, 2);
    auto empty_session = make_session(empty_usb);
    assert(empty_session.open().ok());
    Reader empty_reader({});
    MtpObjectInfoUpload empty_metadata{"empty.dat", 0, 0x10001, 0,
                                        kMtpFormatUndefined};
    handle = 0;
    assert(upload_file_to_mtp(empty_session, empty_reader, empty_metadata, handle).ok());
    assert(handle == 0x7b);
    assert(empty_reader.offset == 0);

    // TransferManager invokes the real MTP upload adapter and receives byte
    // progress from the existing bounded-memory upload path.
    FakeUsb managed_usb;
    append_response(managed_usb, 0);
    append_response(managed_usb, 1, {0x10001, 0, 0x7c});
    append_response(managed_usb, 2);
    auto managed_session = make_session(managed_usb);
    assert(managed_session.open().ok());
    Reader managed_reader(payload, 257);
    MtpUploadTaskContext managed_task{&managed_session, &managed_reader, metadata, 0};
    struct ManagedClock { std::uint64_t now{500}; } managed_clock;
    auto monotonic_tick = [](void* p) -> std::uint64_t {
        return ++static_cast<ManagedClock*>(p)->now;
    };
    TransferManager manager(monotonic_tick, &managed_clock);
    TransferId managed_id = 0;
    assert(manager.enqueue("ps5:/backup.bin", "mtp:/backup.bin", payload.size(),
                           execute_mtp_upload_task, &managed_task, managed_id).ok());
    TransferId executed_id = 0;
    const Status managed_result = manager.run_next(executed_id);
    assert(managed_result.ok() && managed_result.side_effect_committed);
    assert(executed_id == managed_id);
    assert(manager.queue().find(managed_id)->job.state() == TransferState::Completed);
    assert(manager.queue().find(managed_id)->job.transferred_bytes() == payload.size());
    assert(managed_task.created_object_handle == 0x7c);
    assert(managed_reader.offset == payload.size());
}
