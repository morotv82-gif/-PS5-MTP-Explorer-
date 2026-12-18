#include "mtp_explorer/mtp_session.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

using namespace mtp_explorer;

struct FakeUsb {
    std::vector<std::uint8_t> incoming;
    std::size_t read_offset{0};
    std::vector<std::uint8_t> outgoing;
};

static Status fake_write(void* opaque, const std::uint8_t* data,
                         std::size_t size, std::size_t& transferred) {
    auto& f = *static_cast<FakeUsb*>(opaque);
    const std::size_t chunk = size > 3 ? 3 : size; // exercise partial writes
    f.outgoing.insert(f.outgoing.end(), data, data + chunk);
    transferred = chunk;
    return Status::success();
}

static Status fake_read(void* opaque, std::uint8_t* data,
                        std::size_t size, std::size_t& transferred) {
    auto& f = *static_cast<FakeUsb*>(opaque);
    if (f.read_offset >= f.incoming.size()) {
        transferred = 0;
        return Status::failure(ErrorCode::IoError, "no fake response bytes");
    }
    const std::size_t available = f.incoming.size() - f.read_offset;
    transferred = size < available ? size : available;
    if (transferred > 2) transferred = 2; // exercise partial reads
    for (std::size_t i = 0; i < transferred; ++i) {
        data[i] = f.incoming[f.read_offset + i];
    }
    f.read_offset += transferred;
    return Status::success();
}


struct SinkBuffer { std::vector<std::uint8_t> bytes; };
static Status collect_sink(void* opaque, const std::uint8_t* data, std::size_t size) {
    auto& sink = *static_cast<SinkBuffer*>(opaque);
    sink.bytes.insert(sink.bytes.end(), data, data + size);
    return Status::success();
}
static Status failing_sink(void*, const std::uint8_t*, std::size_t) {
    return Status::failure(ErrorCode::IoError, "sink write failed");
}
static bool cancel_now(void*) { return true; }

struct SourceBuffer { const std::vector<std::uint8_t>* bytes; std::size_t offset{0}; };
static Status read_source(void* opaque, std::uint8_t* buffer,
                          std::size_t capacity, std::size_t& produced) {
    auto& source = *static_cast<SourceBuffer*>(opaque);
    const std::size_t left = source.bytes->size() - source.offset;
    produced = left < capacity ? left : capacity;
    for (std::size_t i = 0; i < produced; ++i)
        buffer[i] = (*source.bytes)[source.offset + i];
    source.offset += produced;
    return Status::success();
}

static void append_data(FakeUsb& f, std::uint16_t code, std::uint32_t tx,
                        const std::vector<std::uint8_t>& payload) {
    const std::uint32_t length = static_cast<std::uint32_t>(12 + payload.size());
    const std::array<std::uint8_t, 12> header{
        static_cast<std::uint8_t>(length), static_cast<std::uint8_t>(length >> 8),
        static_cast<std::uint8_t>(length >> 16), static_cast<std::uint8_t>(length >> 24),
        2, 0, static_cast<std::uint8_t>(code), static_cast<std::uint8_t>(code >> 8),
        static_cast<std::uint8_t>(tx), static_cast<std::uint8_t>(tx >> 8),
        static_cast<std::uint8_t>(tx >> 16), static_cast<std::uint8_t>(tx >> 24)
    };
    f.incoming.insert(f.incoming.end(), header.begin(), header.end());
    f.incoming.insert(f.incoming.end(), payload.begin(), payload.end());
}


static void append_response_params(FakeUsb& f, std::uint32_t tx,
                                   const std::vector<std::uint32_t>& params) {
    const std::uint32_t length = static_cast<std::uint32_t>(12 + params.size() * 4);
    const std::array<std::uint8_t, 12> header{
        static_cast<std::uint8_t>(length), static_cast<std::uint8_t>(length >> 8),
        static_cast<std::uint8_t>(length >> 16), static_cast<std::uint8_t>(length >> 24),
        3, 0, 1, 0x20,
        static_cast<std::uint8_t>(tx), static_cast<std::uint8_t>(tx >> 8),
        static_cast<std::uint8_t>(tx >> 16), static_cast<std::uint8_t>(tx >> 24)
    };
    f.incoming.insert(f.incoming.end(), header.begin(), header.end());
    for (std::uint32_t value : params) {
        f.incoming.push_back(static_cast<std::uint8_t>(value));
        f.incoming.push_back(static_cast<std::uint8_t>(value >> 8));
        f.incoming.push_back(static_cast<std::uint8_t>(value >> 16));
        f.incoming.push_back(static_cast<std::uint8_t>(value >> 24));
    }
}

static void append_response(FakeUsb& f, std::uint32_t tx) {
    const std::array<std::uint8_t, 12> response{
        12, 0, 0, 0, 3, 0, 1, 0x20,
        static_cast<std::uint8_t>(tx),
        static_cast<std::uint8_t>(tx >> 8),
        static_cast<std::uint8_t>(tx >> 16),
        static_cast<std::uint8_t>(tx >> 24)
    };
    f.incoming.insert(f.incoming.end(), response.begin(), response.end());
}

int main() {
    FakeUsb fake;
    append_response(fake, 0); // OpenSession response
    append_response(fake, 1); // CloseSession response

    MtpTransport transport{&fake, fake_write, fake_read};
    MtpSession session(transport);

    assert(!session.is_open());
    assert(session.open().ok());
    assert(session.is_open());
    assert(session.next_transaction_id() == 1);

    assert(session.close().ok());
    assert(!session.is_open());
    assert(session.next_transaction_id() == 2);

    // Two command containers: OpenSession (one parameter) and CloseSession.
    assert(fake.outgoing.size() == 12 + 4 + 12);
    assert(fake.outgoing[4] == 1 && fake.outgoing[5] == 0);
    assert(fake.outgoing[6] == 2 && fake.outgoing[7] == 0x10);
    assert(fake.outgoing[12] == 1); // session ID = 1
    assert(fake.outgoing[20] == 1 && fake.outgoing[21] == 0);
    assert(fake.outgoing[22] == 3 && fake.outgoing[23] == 0x10);

    // GetDeviceInfo is a data-in transaction: Data container, then Response.
    FakeUsb device_info_fake;
    append_response(device_info_fake, 0);
    const std::array<std::uint8_t, 15> data_container{
        15, 0, 0, 0, 2, 0, 1, 0x10, 1, 0, 0, 0, 0xaa, 0xbb, 0xcc
    };
    device_info_fake.incoming.insert(device_info_fake.incoming.end(),
                                     data_container.begin(), data_container.end());
    append_response(device_info_fake, 1);
    MtpTransport device_info_transport{
        &device_info_fake, fake_write, fake_read
    };
    MtpSession device_info_session(device_info_transport);
    assert(device_info_session.open().ok());
    std::vector<std::uint8_t> device_info;
    assert(device_info_session.get_device_info_data(device_info).ok());
    assert(device_info.size() == 3);
    assert(device_info[0] == 0xaa && device_info[1] == 0xbb &&
           device_info[2] == 0xcc);
    assert(device_info_session.next_transaction_id() == 2);

    // A data container with the wrong operation code desynchronizes the session.
    FakeUsb malformed_fake;
    append_response(malformed_fake, 0);
    auto malformed_data = data_container;
    malformed_data[6] = 0x02; // GetStorageIDs instead of GetDeviceInfo
    malformed_data[7] = 0x10;
    malformed_fake.incoming.insert(malformed_fake.incoming.end(),
                                   malformed_data.begin(), malformed_data.end());
    MtpTransport malformed_transport{&malformed_fake, fake_write, fake_read};
    MtpSession malformed_session(malformed_transport);
    assert(malformed_session.open().ok());
    std::vector<std::uint8_t> ignored;
    assert(!malformed_session.get_device_info_data(ignored).ok());
    assert(malformed_session.is_poisoned());


    // GetStorageIDs data phase returns a uint32 count and storage IDs.
    FakeUsb storage_fake;
    append_response(storage_fake, 0);
    const std::array<std::uint8_t, 20> storage_data{
        20, 0, 0, 0, 2, 0, 4, 0x10, 1, 0, 0, 0,
        2, 0, 0, 0, 0x00, 0x10, 0, 0
    };
    storage_fake.incoming.insert(storage_fake.incoming.end(),
                                 storage_data.begin(), storage_data.end());
    append_response(storage_fake, 1);
    MtpTransport storage_transport{&storage_fake, fake_write, fake_read};
    MtpSession storage_session(storage_transport);
    assert(storage_session.open().ok());
    std::vector<std::uint8_t> storage_payload;
    assert(storage_session.get_storage_ids_data(storage_payload).ok());
    assert(storage_payload.size() == 8);
    assert(storage_payload[0] == 2 && storage_payload[4] == 0 &&
           storage_payload[5] == 0x10); // storage ID = 0x1000, little-endian


    // A failed data-in operation may legally return a Response without Data.
    FakeUsb rejected_fake;
    append_response(rejected_fake, 0);
    const std::array<std::uint8_t, 12> unsupported_response{
        12, 0, 0, 0, 3, 0, 5, 0x20, 1, 0, 0, 0
    };
    rejected_fake.incoming.insert(rejected_fake.incoming.end(),
                                  unsupported_response.begin(),
                                  unsupported_response.end());
    MtpTransport rejected_transport{&rejected_fake, fake_write, fake_read};
    MtpSession rejected_session(rejected_transport);
    assert(rejected_session.open().ok());
    std::vector<std::uint8_t> rejected_payload;
    assert(!rejected_session.get_storage_ids_data(rejected_payload).ok());
    assert(!rejected_session.is_poisoned());


    FakeUsb stream_fake;
    append_response(stream_fake, 0);
    const std::vector<std::uint8_t> file_bytes(40000, 0x5a);
    append_data(stream_fake, kMtpOpGetObject, 1, file_bytes);
    append_response(stream_fake, 1);
    MtpTransport stream_transport{&stream_fake, fake_write, fake_read};
    MtpSession stream_session(stream_transport);
    assert(stream_session.open().ok());
    SinkBuffer sink;
    assert(stream_session.get_object_stream(0x1234, collect_sink, &sink).ok());
    assert(sink.bytes == file_bytes);
    assert(!stream_session.is_poisoned());

    FakeUsb cancel_fake;
    append_response(cancel_fake, 0);
    append_data(cancel_fake, kMtpOpGetObject, 1, file_bytes);
    MtpTransport cancel_transport{&cancel_fake, fake_write, fake_read};
    MtpSession cancel_session(cancel_transport);
    assert(cancel_session.open().ok());
    SinkBuffer cancelled_sink;
    Status cancelled = cancel_session.get_object_stream(
        7, collect_sink, &cancelled_sink, cancel_now, nullptr);
    assert(cancelled.code == ErrorCode::Cancelled);
    assert(cancel_session.is_poisoned());

    FakeUsb sink_fake;
    append_response(sink_fake, 0);
    append_data(sink_fake, kMtpOpGetObject, 1, file_bytes);
    MtpTransport sink_transport{&sink_fake, fake_write, fake_read};
    MtpSession sink_session(sink_transport);
    assert(sink_session.open().ok());
    Status sink_error = sink_session.get_object_stream(7, failing_sink, nullptr);
    assert(!sink_error.ok());
    assert(sink_session.is_poisoned());


    // SendObjectInfo followed by bounded-memory SendObject data-out.
    FakeUsb upload_fake;
    append_response(upload_fake, 0);
    append_response(upload_fake, 1);
    append_response(upload_fake, 2);
    MtpTransport upload_transport{&upload_fake, fake_write, fake_read};
    MtpSession upload_session(upload_transport);
    assert(upload_session.open().ok());
    const std::array<std::uint8_t, 4> object_info_dataset{1, 2, 3, 4};
    std::vector<std::uint32_t> info_response;
    assert(upload_session.send_object_info_data(
        0x10001, 0, object_info_dataset.data(), object_info_dataset.size(),
        info_response).ok());
    const std::vector<std::uint8_t> upload_bytes(35000, 0x37);
    SourceBuffer upload_source{&upload_bytes};
    assert(upload_session.send_object_stream(
        upload_bytes.size(), read_source, &upload_source).ok());
    assert(upload_source.offset == upload_bytes.size());
    assert(!upload_session.is_poisoned());
    // OpenSession, SendObjectInfo (with two params), SendObject command.
    assert(upload_fake.outgoing.size() == 16 + 20 + 12 + 4 + 12 + 12 + 35000);
    assert(upload_fake.outgoing[6] == 2 && upload_fake.outgoing[7] == 0x10);
    assert(upload_fake.outgoing[22] == 0x0c && upload_fake.outgoing[23] == 0x10);
    assert(upload_fake.outgoing[58] == 0x0d && upload_fake.outgoing[59] == 0x10);


    // High-level upload validates SendObjectInfo response identifiers before streaming bytes.
    FakeUsb high_upload_fake;
    append_response(high_upload_fake, 0);
    append_response_params(high_upload_fake, 1, {0x10001, 0, 0x77});
    append_response(high_upload_fake, 2);
    MtpTransport high_upload_transport{&high_upload_fake, fake_write, fake_read};
    MtpSession high_upload_session(high_upload_transport);
    assert(high_upload_session.open().ok());
    MtpObjectInfoUpload high_upload{"hello.bin", 5, 0x10001, 0, kMtpFormatUndefined};
    const std::vector<std::uint8_t> high_upload_bytes{1, 2, 3, 4, 5};
    SourceBuffer high_upload_source{&high_upload_bytes};
    std::uint32_t uploaded_handle = 0;
    assert(high_upload_session.upload_object(high_upload, read_source, &high_upload_source,
                                             uploaded_handle).ok());
    assert(uploaded_handle == 0x77);
    assert(high_upload_source.offset == high_upload_bytes.size());

    // Oversized objects must be rejected before SendObjectInfo creates a
    // remote placeholder; the only emitted command is OpenSession.
    FakeUsb oversized_upload_fake;
    append_response(oversized_upload_fake, 0);
    MtpTransport oversized_upload_transport{
        &oversized_upload_fake, fake_write, fake_read
    };
    MtpSession oversized_upload_session(oversized_upload_transport);
    assert(oversized_upload_session.open().ok());
    MtpObjectInfoUpload oversized_upload{
        "too-large.bin", static_cast<std::uint64_t>(
            std::numeric_limits<std::uint32_t>::max()), 0x10001, 0,
            kMtpFormatUndefined
    };
    SourceBuffer oversized_source{&high_upload_bytes};
    std::uint32_t oversized_handle = 0;
    const std::size_t bytes_after_open = oversized_upload_fake.outgoing.size();
    const Status oversized_status = oversized_upload_session.upload_object(
        oversized_upload, read_source, &oversized_source, oversized_handle);
    assert(oversized_status.code == ErrorCode::InvalidArgument);
    assert(oversized_handle == 0);
    assert(oversized_source.offset == 0);
    assert(oversized_upload_fake.outgoing.size() == bytes_after_open);

    // A mismatched SendObjectInfo response must stop before any object data is sent.
    FakeUsb bad_upload_fake;
    append_response(bad_upload_fake, 0);
    append_response_params(bad_upload_fake, 1, {0x9999, 0, 0x77});
    MtpTransport bad_upload_transport{&bad_upload_fake, fake_write, fake_read};
    MtpSession bad_upload_session(bad_upload_transport);
    assert(bad_upload_session.open().ok());
    SourceBuffer unused_source{&high_upload_bytes};
    std::uint32_t bad_handle = 0;
    assert(!bad_upload_session.upload_object(high_upload, read_source, &unused_source,
                                             bad_handle).ok());
    assert(bad_upload_session.is_poisoned());
    assert(unused_source.offset == 0);


    // A transport loss during a data phase poisons the current session.
    // Subsequent commands must not be written onto the desynchronized stream.
    FakeUsb disconnected_fake;
    append_response(disconnected_fake, 0);
    MtpTransport disconnected_transport{
        &disconnected_fake, fake_write, fake_read
    };
    MtpSession disconnected_session(disconnected_transport);
    assert(disconnected_session.open().ok());
    std::vector<std::uint8_t> incomplete_payload;
    Status disconnected_result =
        disconnected_session.get_device_info_data(incomplete_payload);
    assert(!disconnected_result.ok());
    assert(disconnected_session.is_poisoned());
    assert(disconnected_session.is_open());
    const std::size_t writes_before_reuse = disconnected_fake.outgoing.size();
    assert(!disconnected_session.get_storage_ids_data(incomplete_payload).ok());
    assert(disconnected_fake.outgoing.size() == writes_before_reuse);
    assert(!disconnected_session.open().ok());
    assert(disconnected_fake.outgoing.size() == writes_before_reuse);

    // An adapter can explicitly report physical detach. The session becomes
    // closed and permanently unusable; close() must not issue a stale command.
    FakeUsb detached_fake;
    append_response(detached_fake, 0);
    MtpTransport detached_transport{&detached_fake, fake_write, fake_read};
    MtpSession detached_session(detached_transport);
    assert(detached_session.open().ok());
    const std::size_t writes_before_detach = detached_fake.outgoing.size();
    detached_session.notify_transport_lost();
    assert(!detached_session.is_open());
    assert(detached_session.is_poisoned());
    assert(!detached_session.open().ok());
    assert(detached_session.close().ok());
    assert(detached_fake.outgoing.size() == writes_before_detach);
    return 0;
}
