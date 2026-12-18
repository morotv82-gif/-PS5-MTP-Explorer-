#include "mtp_explorer/mtp_wire_session.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

using namespace mtp_explorer;

struct FakeWire {
    std::array<std::uint8_t, 1024> input{};
    std::size_t input_size{0};
    std::size_t input_offset{0};
    std::array<std::uint8_t, 64 * 1024> output{};
    std::size_t output_size{0};
    std::size_t max_chunk{5};
};

static void append_header(FakeWire& fake, std::uint32_t length,
                          MtpContainerType type, std::uint16_t code,
                          std::uint32_t transaction) {
    std::uint8_t bytes[kMtpContainerHeaderSize]{};
    const MtpContainerHeader header{length, type, code, transaction};
    assert(encode_mtp_container_header(header, bytes, sizeof(bytes), UINT32_MAX));
    for (std::uint8_t byte : bytes) fake.input[fake.input_size++] = byte;
}

static void append_response(FakeWire& fake, std::uint32_t transaction,
                            std::uint16_t code = 0x2001) {
    append_header(fake, 12, MtpContainerType::Response, code, transaction);
}

static void append_data(FakeWire& fake, std::uint16_t operation,
                        std::uint32_t transaction,
                        const std::uint8_t* payload, std::size_t size) {
    append_header(fake, static_cast<std::uint32_t>(12 + size),
                  MtpContainerType::Data, operation, transaction);
    for (std::size_t i = 0; i < size; ++i)
        fake.input[fake.input_size++] = payload[i];
}

static int fake_read(void* opaque, std::uint8_t* output, std::uint32_t capacity,
                     std::uint32_t* transferred) {
    auto& fake = *static_cast<FakeWire*>(opaque);
    const std::size_t remaining = fake.input_size - fake.input_offset;
    std::size_t count = capacity < remaining ? capacity : remaining;
    if (count > fake.max_chunk) count = fake.max_chunk;
    for (std::size_t i = 0; i < count; ++i)
        output[i] = fake.input[fake.input_offset + i];
    fake.input_offset += count;
    *transferred = static_cast<std::uint32_t>(count);
    return 0;
}

static int fake_write(void* opaque, const std::uint8_t* input,
                      std::uint32_t size, std::uint32_t* transferred) {
    auto& fake = *static_cast<FakeWire*>(opaque);
    std::size_t count = size < fake.max_chunk ? size : fake.max_chunk;
    if (fake.output_size + count > fake.output.size()) return 28;
    for (std::size_t i = 0; i < count; ++i)
        fake.output[fake.output_size + i] = input[i];
    fake.output_size += count;
    *transferred = static_cast<std::uint32_t>(count);
    return 0;
}

static void append_response_params(FakeWire& fake, std::uint32_t transaction,
                                   std::uint16_t code, std::uint32_t parameter) {
    append_header(fake, 16, MtpContainerType::Response, code, transaction);
    for (unsigned shift = 0; shift < 32; shift += 8)
        fake.input[fake.input_size++] = static_cast<std::uint8_t>(parameter >> shift);
}

struct Sink {
    std::array<std::uint8_t, 64> bytes{};
    std::size_t size{0};
};
static int collect(void* opaque, const std::uint8_t* data, std::size_t size) {
    auto& sink = *static_cast<Sink*>(opaque);
    if (sink.size + size > sink.bytes.size()) return 1;
    for (std::size_t i = 0; i < size; ++i) sink.bytes[sink.size + i] = data[i];
    sink.size += size;
    return 0;
}

struct Source {
    const std::uint8_t* bytes{nullptr};
    std::size_t size{0};
    std::size_t offset{0};
    std::size_t max_chunk{2};
};
struct CancelAfterFinalProgress {
    bool cancelled{false};
};
static int cancel_after_final_progress(void* opaque) {
    return static_cast<CancelAfterFinalProgress*>(opaque)->cancelled ? 1 : 0;
}
static void cancel_when_complete(void* opaque, std::uint64_t transferred,
                                 std::uint64_t total) {
    if (transferred == total)
        static_cast<CancelAfterFinalProgress*>(opaque)->cancelled = true;
}
static void cancel_after_first_chunk(void* opaque, std::uint64_t transferred,
                                     std::uint64_t) {
    if (transferred != 0)
        static_cast<CancelAfterFinalProgress*>(opaque)->cancelled = true;
}
static int produce(void* opaque, std::uint8_t* output,
                   std::size_t capacity, std::size_t* produced) {
    auto& source = *static_cast<Source*>(opaque);
    std::size_t count = source.size - source.offset;
    if (count > capacity) count = capacity;
    if (count > source.max_chunk) count = source.max_chunk;
    for (std::size_t i = 0; i < count; ++i)
        output[i] = source.bytes[source.offset + i];
    source.offset += count;
    *produced = count;
    return 0;
}

int main() {
    FakeWire fake;
    const std::uint8_t info_payload[] = {1, 2, 3, 4};
    const std::uint8_t object_payload[] = {9, 8, 7, 6, 5};
    append_response(fake, 0);
    append_data(fake, 0x1001, 1, info_payload, sizeof(info_payload));
    append_response(fake, 1);
    append_data(fake, 0x1009, 2, object_payload, sizeof(object_payload));
    append_response(fake, 2);
    append_header(fake, 16, MtpContainerType::Response, 0x2001, 3);
    fake.input[fake.input_size++] = 0x78;
    fake.input[fake.input_size++] = 0x56;
    fake.input[fake.input_size++] = 0x34;
    fake.input[fake.input_size++] = 0x12;
    append_response(fake, 4);
    append_response(fake, 5);

    MtpWireSession session{};
    mtp_wire_session_init(&session, {&fake, fake_write, fake_read});
    assert(mtp_wire_session_open(&session).ok());
    assert(session.is_open && !session.poisoned && session.next_transaction_id == 1);

    Sink info;
    MtpWireDataResponse response{};
    assert(mtp_wire_get_data(&session, 0x1001, nullptr, 0,
                             collect, &info, &response).ok());
    assert(response.code == 0x2001 && info.size == sizeof(info_payload));
    for (std::size_t i = 0; i < info.size; ++i) assert(info.bytes[i] == info_payload[i]);

    Sink object;
    assert(mtp_wire_get_object_stream(&session, 0x1234, collect, &object).ok());
    assert(object.size == sizeof(object_payload));
    for (std::size_t i = 0; i < object.size; ++i) assert(object.bytes[i] == object_payload[i]);

    const std::uint32_t send_parameters[] = {7, 0};
    const std::uint8_t metadata[] = {0xaa, 0xbb, 0xcc};
    MtpWireDataResponse send_response{};
    assert(mtp_wire_send_data(&session, 0x100c, send_parameters, 2,
                              metadata, sizeof(metadata), &send_response).ok());
    assert(send_response.code == 0x2001 && send_response.parameter_count == 1);
    assert(send_response.parameters[0] == 0x12345678);

    const std::uint8_t upload[] = {4, 3, 2, 1, 0};
    Source source{upload, sizeof(upload), 0};
    assert(mtp_wire_send_object_stream(&session, sizeof(upload), produce, &source).ok());
    assert(source.offset == sizeof(upload));
    assert(mtp_wire_session_close(&session).ok());
    assert(!session.is_open && !session.poisoned);
    assert(fake.input_offset == fake.input_size);
    assert(fake.output_size > 12 + 4 + 12 + 12 + sizeof(upload));

    FakeWire malformed;
    append_response(malformed, 99);
    MtpWireSession broken{};
    mtp_wire_session_init(&broken, {&malformed, fake_write, fake_read});
    assert(!mtp_wire_session_open(&broken).ok());
    assert(broken.poisoned);

    // OpenSession and CloseSession responses must not carry parameters.
    FakeWire malformed_open_parameters;
    append_header(malformed_open_parameters, 16, MtpContainerType::Response,
                  0x2001, 0);
    for (std::uint8_t byte : {std::uint8_t{1}, std::uint8_t{0},
                              std::uint8_t{0}, std::uint8_t{0}})
        malformed_open_parameters.input[malformed_open_parameters.input_size++] = byte;
    MtpWireSession malformed_open{};
    mtp_wire_session_init(&malformed_open,
                          {&malformed_open_parameters, fake_write, fake_read});
    const MtpWireStatus malformed_open_status = mtp_wire_session_open(&malformed_open);
    assert(!malformed_open_status.ok());
    assert(malformed_open.poisoned && !malformed_open.is_open);

    FakeWire malformed_close_parameters;
    append_response(malformed_close_parameters, 0);
    append_header(malformed_close_parameters, 16, MtpContainerType::Response,
                  0x2001, 1);
    for (std::uint8_t byte : {std::uint8_t{1}, std::uint8_t{0},
                              std::uint8_t{0}, std::uint8_t{0}})
        malformed_close_parameters.input[malformed_close_parameters.input_size++] = byte;
    MtpWireSession malformed_close{};
    mtp_wire_session_init(&malformed_close,
                          {&malformed_close_parameters, fake_write, fake_read});
    assert(mtp_wire_session_open(&malformed_close).ok());
    const MtpWireStatus malformed_close_status = mtp_wire_session_close(&malformed_close);
    assert(!malformed_close_status.ok());
    assert(malformed_close.poisoned && malformed_close.is_open);

    FakeWire stalled;
    append_response(stalled, 0);
    stalled.max_chunk = 0;
    MtpWireSession no_progress{};
    mtp_wire_session_init(&no_progress, {&stalled, fake_write, fake_read});
    const MtpWireStatus failed = mtp_wire_session_open(&no_progress);
    assert(!failed.ok() && failed.error == MtpWireError::IoError);
    assert(no_progress.poisoned);

    FakeWire detached;
    append_response(detached, 0);
    MtpWireSession disconnected{};
    mtp_wire_session_init(&disconnected, {&detached, fake_write, fake_read});
    assert(mtp_wire_session_open(&disconnected).ok());
    mtp_wire_session_transport_lost(&disconnected);
    assert(!disconnected.is_open && disconnected.poisoned);
    assert(!mtp_wire_session_open(&disconnected).ok());

    // A well-formed device rejection consumes its response and leaves the
    // transaction channel synchronized for the next operation.
    FakeWire rejected;
    append_response(rejected, 0);
    append_response(rejected, 1, 0x2009);
    append_data(rejected, 0x1001, 2, info_payload, sizeof(info_payload));
    append_response(rejected, 2);
    append_response(rejected, 3);
    MtpWireSession rejected_session{};
    mtp_wire_session_init(&rejected_session, {&rejected, fake_write, fake_read});
    assert(mtp_wire_session_open(&rejected_session).ok());
    MtpWireObjectRead rejected_reader{};
    const MtpWireStatus rejected_status =
        mtp_wire_object_read_begin(&rejected_session, 0xdead, &rejected_reader);
    assert(!rejected_status.ok() && !rejected_session.poisoned && !rejected_reader.active);
    Sink after_rejection;
    assert(mtp_wire_get_data(&rejected_session, 0x1001, nullptr, 0,
                             collect, &after_rejection, nullptr).ok());
    assert(after_rejection.size == sizeof(info_payload));
    assert(mtp_wire_session_close(&rejected_session).ok());

    // Abandoning a partially consumed object data phase poisons the session.
    FakeWire abandoned;
    append_response(abandoned, 0);
    append_data(abandoned, 0x1009, 1, object_payload, sizeof(object_payload));
    append_response(abandoned, 1);
    MtpWireSession abandoned_session{};
    mtp_wire_session_init(&abandoned_session, {&abandoned, fake_write, fake_read});
    assert(mtp_wire_session_open(&abandoned_session).ok());
    MtpWireObjectRead abandoned_reader{};
    assert(mtp_wire_object_read_begin(&abandoned_session, 0x1234, &abandoned_reader).ok());
    std::uint8_t partial[2]{};
    std::size_t partial_size = 0;
    assert(mtp_wire_object_read(&abandoned_reader, partial, sizeof(partial), &partial_size).ok());
    assert(partial_size == sizeof(partial));
    mtp_wire_object_read_abort(&abandoned_reader);
    assert(abandoned_session.poisoned);
    assert(!mtp_wire_session_close(&abandoned_session).ok());

    // Successful GetObject responses must not carry unexpected parameters.
    FakeWire get_object_extra_parameters;
    append_response(get_object_extra_parameters, 0);
    append_data(get_object_extra_parameters, 0x1009, 1, object_payload, sizeof(object_payload));
    append_response_params(get_object_extra_parameters, 1, 0x2001, 0xfeed);
    MtpWireSession get_extra_session{};
    mtp_wire_session_init(&get_extra_session,
                          {&get_object_extra_parameters, fake_write, fake_read});
    assert(mtp_wire_session_open(&get_extra_session).ok());
    Sink get_extra_sink;
    const MtpWireStatus get_extra_status = mtp_wire_get_object_stream(
        &get_extra_session, 0x1234, collect, &get_extra_sink);
    assert(!get_extra_status.ok() && get_extra_session.poisoned);

    // The pull reader applies the same strict successful-response validation.
    FakeWire pull_extra_parameters;
    append_response(pull_extra_parameters, 0);
    append_data(pull_extra_parameters, 0x1009, 1, object_payload, sizeof(object_payload));
    append_response_params(pull_extra_parameters, 1, 0x2001, 0xbeef);
    MtpWireSession pull_extra_session{};
    mtp_wire_session_init(&pull_extra_session,
                          {&pull_extra_parameters, fake_write, fake_read});
    assert(mtp_wire_session_open(&pull_extra_session).ok());
    MtpWireObjectRead pull_reader{};
    assert(mtp_wire_object_read_begin(&pull_extra_session, 0x1234, &pull_reader).ok());
    std::uint8_t pull_buffer[16]{};
    std::size_t pull_size = 0;
    assert(mtp_wire_object_read(&pull_reader, pull_buffer, sizeof(pull_buffer), &pull_size).ok());
    assert(pull_size == sizeof(object_payload));
    const MtpWireStatus pull_finish = mtp_wire_object_read_finish(&pull_reader);
    assert(!pull_finish.ok() && pull_extra_session.poisoned);

    // A successful SendObject response with parameters is malformed and must
    // poison the session; the caller must defer cleanup until reconnect.
    FakeWire send_extra_parameters;
    append_response(send_extra_parameters, 0);
    append_response_params(send_extra_parameters, 1, 0x2001, 0xcafe);
    MtpWireSession send_extra_session{};
    mtp_wire_session_init(&send_extra_session,
                          {&send_extra_parameters, fake_write, fake_read});
    assert(mtp_wire_session_open(&send_extra_session).ok());
    Source send_extra_source{upload, sizeof(upload), 0};
    const MtpWireStatus send_extra_status = mtp_wire_send_object_stream(
        &send_extra_session, sizeof(upload), produce, &send_extra_source);
    assert(!send_extra_status.ok() && send_extra_session.poisoned);

    // A rejected SendObject response leaves the transaction stream aligned,
    // allowing the caller to remove the object created by SendObjectInfo.
    FakeWire failed_upload;
    append_response(failed_upload, 0);
    append_response(failed_upload, 1, 0x2009);
    append_response(failed_upload, 2);
    append_response(failed_upload, 3);
    MtpWireSession failed_upload_session{};
    mtp_wire_session_init(&failed_upload_session,
                          {&failed_upload, fake_write, fake_read});
    assert(mtp_wire_session_open(&failed_upload_session).ok());
    Source failed_source{upload, sizeof(upload), 0};
    const MtpWireStatus send_failed = mtp_wire_send_object_stream(
        &failed_upload_session, sizeof(upload), produce, &failed_source);
    assert(!send_failed.ok());
    assert(send_failed.error == MtpWireError::ProtocolError);
    assert(!failed_upload_session.poisoned);
    assert(mtp_wire_delete_object(&failed_upload_session, 0x1234).ok());
    assert(mtp_wire_session_close(&failed_upload_session).ok());
    assert(failed_upload.input_offset == failed_upload.input_size);

    // Recovery cleanup is idempotent: a device reporting InvalidObjectHandle
    // means the incomplete object was already removed by an earlier attempt.
    FakeWire already_deleted;
    append_response(already_deleted, 0);
    append_response(already_deleted, 1, 0x2009);
    append_response(already_deleted, 2);
    MtpWireSession already_deleted_session{};
    mtp_wire_session_init(&already_deleted_session,
                          {&already_deleted, fake_write, fake_read});
    assert(mtp_wire_session_open(&already_deleted_session).ok());
    assert(mtp_wire_delete_object(&already_deleted_session, 0x1234).ok());
    assert(!already_deleted_session.poisoned);
    assert(mtp_wire_session_close(&already_deleted_session).ok());
    assert(already_deleted.input_offset == already_deleted.input_size);

    // DeleteObject must reject unexpected parameters even when the
    // device reports success; the response is consumed but the session is
    // no longer trusted for subsequent operations.
    FakeWire malformed_delete_success;
    append_response(malformed_delete_success, 0);
    append_response_params(malformed_delete_success, 1, 0x2001, 0x12345678);
    MtpWireSession malformed_delete_session{};
    mtp_wire_session_init(&malformed_delete_session,
                          {&malformed_delete_success, fake_write, fake_read});
    assert(mtp_wire_session_open(&malformed_delete_session).ok());
    const MtpWireStatus malformed_delete_status =
        mtp_wire_delete_object(&malformed_delete_session, 0x1234);
    assert(!malformed_delete_status.ok());
    assert(malformed_delete_session.poisoned);
    assert(malformed_delete_success.input_offset == malformed_delete_success.input_size);

    // InvalidObjectHandle remains an idempotent cleanup success only when
    // the response has the required zero-parameter shape.
    FakeWire malformed_missing_handle;
    append_response(malformed_missing_handle, 0);
    append_response_params(malformed_missing_handle, 1, 0x2009, 0xabcdef01);
    MtpWireSession malformed_missing_session{};
    mtp_wire_session_init(&malformed_missing_session,
                          {&malformed_missing_handle, fake_write, fake_read});
    assert(mtp_wire_session_open(&malformed_missing_session).ok());
    const MtpWireStatus malformed_missing_status =
        mtp_wire_delete_object(&malformed_missing_session, 0x1234);
    assert(!malformed_missing_status.ok());
    assert(malformed_missing_session.poisoned);
    assert(malformed_missing_handle.input_offset == malformed_missing_handle.input_size);

    // Cancellation requested by the final progress notification must consume
    // the SendObject response and leave the channel usable for DeleteObject.
    FakeWire cancelled_at_end;
    append_response(cancelled_at_end, 0);
    append_response(cancelled_at_end, 1);
    append_response(cancelled_at_end, 2);
    append_response(cancelled_at_end, 3);
    MtpWireSession cancelled_at_end_session{};
    mtp_wire_session_init(&cancelled_at_end_session,
                          {&cancelled_at_end, fake_write, fake_read});
    assert(mtp_wire_session_open(&cancelled_at_end_session).ok());
    Source final_source{upload, sizeof(upload), 0};
    CancelAfterFinalProgress cancel_state{};
    const MtpWireStatus cancelled_status = mtp_wire_send_object_stream(
        &cancelled_at_end_session, sizeof(upload), produce, &final_source,
        cancel_after_final_progress, &cancel_state,
        cancel_when_complete, &cancel_state);
    assert(!cancelled_status.ok());
    assert(cancelled_status.error == MtpWireError::Cancelled);
    assert(!cancelled_at_end_session.poisoned);
    assert(mtp_wire_delete_object(&cancelled_at_end_session, 0x1234).ok());
    assert(mtp_wire_session_close(&cancelled_at_end_session).ok());
    assert(cancelled_at_end.input_offset == cancelled_at_end.input_size);

    // Mid-stream cancellation cannot complete the declared MTP data container;
    // poison the session and defer DeleteObject until a reconnect.
    FakeWire cancelled_mid_stream;
    append_response(cancelled_mid_stream, 0);
    MtpWireSession cancelled_mid_session{};
    mtp_wire_session_init(&cancelled_mid_session,
                          {&cancelled_mid_stream, fake_write, fake_read});
    assert(mtp_wire_session_open(&cancelled_mid_session).ok());
    // Use a payload larger than the 16 KiB wire chunk. The producer can
    // fill the requested buffer, so cancellation after the first progress
    // callback must stop at the first chunk boundary rather than after a
    // tiny partial write.
    std::array<std::uint8_t, 32 * 1024> multi_chunk_payload{};
    Source mid_source{multi_chunk_payload.data(), multi_chunk_payload.size(), 0,
                      multi_chunk_payload.size()};
    CancelAfterFinalProgress mid_cancel_state{};
    const MtpWireStatus mid_cancel_status = mtp_wire_send_object_stream(
        &cancelled_mid_session, multi_chunk_payload.size(), produce, &mid_source,
        cancel_after_final_progress, &mid_cancel_state,
        cancel_after_first_chunk, &mid_cancel_state);
    assert(!mid_cancel_status.ok());
    assert(mid_cancel_status.error == MtpWireError::Cancelled);
    assert(cancelled_mid_session.poisoned);
    assert(mid_source.offset == 16 * 1024);
    assert(cancelled_mid_stream.output_size >= 16 * 1024);
    assert(cancelled_mid_stream.output_size <= 16 * 1024 + 64);
    assert(cancelled_mid_stream.input_offset == cancelled_mid_stream.input_size);
    return 0;
}
