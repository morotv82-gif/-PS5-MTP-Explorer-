#include "mtp_explorer/mtp_wire_session.hpp"
#include "mtp_explorer/mtp_command.hpp"


namespace mtp_explorer {
namespace {

constexpr uint16_t kOpenSession = 0x1002;
constexpr uint16_t kCloseSession = 0x1003;
constexpr uint16_t kGetObject = 0x1009;
constexpr uint16_t kDeleteObject = 0x100b;
constexpr uint16_t kSendObject = 0x100d;
constexpr uint16_t kResponseOk = 0x2001;
constexpr uint16_t kResponseInvalidObjectHandle = 0x2009;
constexpr size_t kChunkSize = 16 * 1024;

MtpWireStatus failure(MtpWireError error, int system_error = 0) noexcept {
    return {error, system_error};
}

MtpWireStatus write_exact(MtpWireSession* session, const uint8_t* data,
                          size_t size) noexcept {
    if (size && !data) return failure(MtpWireError::InvalidArgument);
    if (size && !session->transport.bulk_write)
        return failure(MtpWireError::NotConnected);
    size_t offset = 0;
    while (offset < size) {
        const size_t remaining = size - offset;
        const uint32_t request = remaining > 0xffffffffu
            ? 0xffffffffu : static_cast<uint32_t>(remaining);
        uint32_t actual = 0;
        const int error = session->transport.bulk_write(
            session->transport.context, data + offset, request, &actual);
        if (error) return failure(MtpWireError::IoError, error);
        if (actual == 0 || actual > request)
            return failure(MtpWireError::IoError);
        offset += actual;
    }
    return {};
}

MtpWireStatus read_exact(MtpWireSession* session, uint8_t* data,
                         size_t size) noexcept {
    if (size && !data) return failure(MtpWireError::InvalidArgument);
    if (size && !session->transport.bulk_read)
        return failure(MtpWireError::NotConnected);
    size_t offset = 0;
    while (offset < size) {
        const size_t remaining = size - offset;
        const uint32_t request = remaining > 0xffffffffu
            ? 0xffffffffu : static_cast<uint32_t>(remaining);
        uint32_t actual = 0;
        const int error = session->transport.bulk_read(
            session->transport.context, data + offset, request, &actual);
        if (error) return failure(MtpWireError::IoError, error);
        if (actual == 0 || actual > request)
            return failure(MtpWireError::IoError);
        offset += actual;
    }
    return {};
}

MtpWireStatus read_response(MtpWireSession* session, uint32_t transaction,
                            MtpWireDataResponse* output) noexcept {
    uint8_t header[kMtpContainerHeaderSize]{};
    uint8_t params[20]{};
    MtpResponse decoded{};
    MtpWireStatus status = read_exact(session, header, sizeof(header));
    if (!status.ok()) return status;
    MtpContainerHeader parsed{};
    if (!decode_mtp_container_header(header, sizeof(header), parsed,
                                     session->max_container_size) ||
        parsed.type != MtpContainerType::Response ||
        parsed.transaction_id != transaction ||
        parsed.length < kMtpContainerHeaderSize ||
        parsed.length > kMtpContainerHeaderSize + sizeof(params) ||
        ((parsed.length - kMtpContainerHeaderSize) % 4) != 0)
        return failure(MtpWireError::ProtocolError);
    const size_t bytes = parsed.length - kMtpContainerHeaderSize;
    if (bytes) {
        status = read_exact(session, params, bytes);
        if (!status.ok()) return status;
    }
    if (!decode_mtp_response(header, sizeof(header), params, bytes,
                             transaction, session->max_container_size, decoded))
        return failure(MtpWireError::ProtocolError);
    if (output) {
        output->code = decoded.code;
        output->parameter_count = decoded.parameter_count;
        for (size_t i = 0; i < decoded.parameter_count; ++i)
            output->parameters[i] = decoded.parameters[i];
    }
    return {};
}

MtpWireStatus send_command(MtpWireSession* session, uint16_t operation,
                           const uint32_t* parameters, size_t count,
                           uint32_t* transaction) noexcept {
    if (session->poisoned) return failure(MtpWireError::ProtocolError);
    if (count > kMtpMaxCommandParameters || (count && !parameters))
        return failure(MtpWireError::InvalidArgument);
    if (session->next_transaction_id == 0xffffffffu) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    uint8_t bytes[kMtpMaxCommandSize]{};
    size_t size = 0;
    *transaction = session->next_transaction_id++;
    if (!encode_mtp_command(operation, *transaction, parameters, count,
                            session->max_container_size, bytes, sizeof(bytes), size))
        return failure(MtpWireError::InvalidArgument);
    MtpWireStatus status = write_exact(session, bytes, size);
    if (!status.ok()) session->poisoned = 1;
    return status;
}

MtpWireStatus stream_in_payload(MtpWireSession* session, uint32_t remaining,
                                MtpWireDataSink sink, void* context,
                                MtpWireCancelCheck cancel, void* cancel_context) noexcept {
    uint8_t chunk[kChunkSize];
    while (remaining) {
        if (cancel && cancel(cancel_context)) {
            session->poisoned = 1;
            return failure(MtpWireError::Cancelled);
        }
        const size_t count = remaining < sizeof(chunk) ? remaining : sizeof(chunk);
        MtpWireStatus status = read_exact(session, chunk, count);
        if (!status.ok()) return status;
        if (!sink || sink(context, chunk, count) != 0)
            return failure(MtpWireError::SinkError);
        remaining -= static_cast<uint32_t>(count);
    }
    return {};
}

} // namespace

void mtp_wire_session_init(MtpWireSession* session, MtpWireTransport transport,
                           uint32_t max_container_size) noexcept {
    if (!session) return;
    *session = {};
    session->transport = transport;
    session->max_container_size = max_container_size < kMtpContainerHeaderSize
        ? kDefaultMaxMtpContainerSize : max_container_size;
}

void mtp_wire_session_transport_lost(MtpWireSession* session) noexcept {
    if (!session) return;
    session->is_open = 0;
    session->poisoned = 1;
}

MtpWireStatus mtp_wire_session_open(MtpWireSession* session) noexcept {
    if (!session) return failure(MtpWireError::InvalidArgument);
    if (session->poisoned) return failure(MtpWireError::ProtocolError);
    if (session->is_open) return {};
    const uint32_t id = 1;
    uint32_t transaction = 0;
    MtpWireStatus status = send_command(session, kOpenSession, &id, 1, &transaction);
    if (!status.ok()) return status;
    MtpWireDataResponse response{};
    status = read_response(session, transaction, &response);
    if (!status.ok()) { session->poisoned = 1; return status; }
    if (response.code != kResponseOk) return failure(MtpWireError::ProtocolError);
    if (response.parameter_count != 0) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    session->is_open = 1;
    return {};
}

MtpWireStatus mtp_wire_session_close(MtpWireSession* session) noexcept {
    if (!session) return failure(MtpWireError::InvalidArgument);
    if (!session->is_open) return {};
    if (session->poisoned) return failure(MtpWireError::ProtocolError);
    uint32_t transaction = 0;
    MtpWireStatus status = send_command(session, kCloseSession, nullptr, 0, &transaction);
    if (!status.ok()) return status;
    MtpWireDataResponse response{};
    status = read_response(session, transaction, &response);
    if (!status.ok()) { session->poisoned = 1; return status; }
    if (response.code != kResponseOk) return failure(MtpWireError::ProtocolError);
    if (response.parameter_count != 0) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    session->is_open = 0;
    return {};
}

MtpWireStatus mtp_wire_get_data(MtpWireSession* session, uint16_t operation,
                                const uint32_t* parameters, size_t parameter_count,
                                MtpWireDataSink sink, void* sink_context,
                                MtpWireDataResponse* response) noexcept {
    if (!session || !session->is_open || !sink)
        return failure(MtpWireError::InvalidArgument);
    uint32_t transaction = 0;
    MtpWireStatus status = send_command(session, operation, parameters,
                                        parameter_count, &transaction);
    if (!status.ok()) return status;

    uint8_t raw[kMtpContainerHeaderSize]{};
    status = read_exact(session, raw, sizeof(raw));
    if (!status.ok()) { session->poisoned = 1; return status; }
    MtpContainerHeader first{};
    if (!decode_mtp_container_header(raw, sizeof(raw), first,
                                     session->max_container_size) ||
        first.transaction_id != transaction) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }

    if (first.type == MtpContainerType::Data) {
        if (first.code != operation || first.length < kMtpContainerHeaderSize) {
            session->poisoned = 1;
            return failure(MtpWireError::ProtocolError);
        }
        const uint32_t payload = first.length - kMtpContainerHeaderSize;
        status = stream_in_payload(session, payload, sink, sink_context, nullptr, nullptr);
        if (!status.ok()) { session->poisoned = 1; return status; }
        status = read_response(session, transaction, response);
    } else if (first.type == MtpContainerType::Response) {
        uint8_t params[20]{};
        MtpResponse decoded{};
        if (first.length < kMtpContainerHeaderSize ||
            first.length > kMtpContainerHeaderSize + sizeof(params) ||
            ((first.length - kMtpContainerHeaderSize) % 4) != 0) {
            session->poisoned = 1;
            return failure(MtpWireError::ProtocolError);
        }
        const size_t bytes = first.length - kMtpContainerHeaderSize;
        if (bytes) {
            status = read_exact(session, params, bytes);
            if (!status.ok()) { session->poisoned = 1; return status; }
        }
        if (!decode_mtp_response(raw, sizeof(raw), params, bytes, transaction,
                                 session->max_container_size, decoded)) {
            session->poisoned = 1;
            return failure(MtpWireError::ProtocolError);
        }
        if (response) {
            response->code = decoded.code;
            response->parameter_count = decoded.parameter_count;
            for (size_t i = 0; i < decoded.parameter_count; ++i)
                response->parameters[i] = decoded.parameters[i];
        }
        return {};
    } else {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    if (!status.ok()) session->poisoned = 1;
    return status;
}

MtpWireStatus mtp_wire_object_read_begin(MtpWireSession* session,
                                         uint32_t object_handle,
                                         MtpWireObjectRead* reader) noexcept {
    if (!session || !reader || !session->is_open || session->poisoned)
        return failure(MtpWireError::InvalidArgument);
    *reader = {};
    uint32_t transaction = 0;
    MtpWireStatus status = send_command(session, kGetObject, &object_handle, 1, &transaction);
    if (!status.ok()) return status;

    uint8_t raw[kMtpContainerHeaderSize]{};
    status = read_exact(session, raw, sizeof(raw));
    if (!status.ok()) {
        session->poisoned = 1;
        return status;
    }
    MtpContainerHeader data{};
    if (!decode_mtp_container_header(raw, sizeof(raw), data, 0xffffffffu) ||
        data.transaction_id != transaction || data.length < kMtpContainerHeaderSize) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    if (data.type == MtpContainerType::Response) {
        uint8_t params[20]{};
        const size_t parameter_bytes = data.length - kMtpContainerHeaderSize;
        if (parameter_bytes > sizeof(params) || (parameter_bytes % 4) != 0) {
            session->poisoned = 1;
            return failure(MtpWireError::ProtocolError);
        }
        if (parameter_bytes) {
            status = read_exact(session, params, parameter_bytes);
            if (!status.ok()) {
                session->poisoned = 1;
                return status;
            }
        }
        MtpResponse rejected{};
        if (!decode_mtp_response(raw, sizeof(raw), params, parameter_bytes,
                                 transaction, 0xffffffffu, rejected)) {
            session->poisoned = 1;
            return failure(MtpWireError::ProtocolError);
        }
        // A well-formed device rejection is a completed transaction. The
        // transport remains synchronized and can be used for later commands.
        return failure(MtpWireError::ProtocolError);
    }
    if (data.type != MtpContainerType::Data || data.code != kGetObject) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    reader->session = session;
    reader->transaction_id = transaction;
    reader->remaining_bytes = data.length - kMtpContainerHeaderSize;
    reader->active = 1;
    return {};
}

MtpWireStatus mtp_wire_object_read_finish(MtpWireObjectRead* reader) noexcept {
    if (!reader || !reader->active || !reader->session ||
        reader->remaining_bytes != 0)
        return failure(MtpWireError::InvalidArgument);
    MtpWireDataResponse response{};
    MtpWireStatus status = read_response(reader->session, reader->transaction_id, &response);
    if (!status.ok()) {
        reader->session->poisoned = 1;
        reader->active = 0;
        return status;
    }
    reader->active = 0;
    if (response.code != kResponseOk)
        return failure(MtpWireError::ProtocolError);
    if (response.parameter_count != 0) {
        reader->session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    return {};
}

MtpWireStatus mtp_wire_object_read(MtpWireObjectRead* reader, uint8_t* output,
                                   size_t capacity, size_t* bytes_read) noexcept {
    if (!reader || !reader->active || !reader->session || !bytes_read ||
        (capacity && !output))
        return failure(MtpWireError::InvalidArgument);
    *bytes_read = 0;
    if (reader->remaining_bytes == 0)
        return mtp_wire_object_read_finish(reader);
    if (capacity == 0) return failure(MtpWireError::InvalidArgument);

    const size_t count = reader->remaining_bytes < capacity
        ? reader->remaining_bytes : capacity;
    MtpWireStatus status = read_exact(reader->session, output, count);
    if (!status.ok()) {
        reader->session->poisoned = 1;
        reader->active = 0;
        return status;
    }
    reader->remaining_bytes -= static_cast<uint32_t>(count);
    *bytes_read = count;
    return {};
}

void mtp_wire_object_read_abort(MtpWireObjectRead* reader) noexcept {
    if (!reader || !reader->active) return;
    if (reader->session) reader->session->poisoned = 1;
    reader->active = 0;
}

MtpWireStatus mtp_wire_get_object_stream(MtpWireSession* session,
                                         uint32_t object_handle,
                                         MtpWireDataSink sink, void* sink_context,
                                         MtpWireCancelCheck is_cancelled,
                                         void* cancel_context) noexcept {
    if (!session || !session->is_open || !sink)
        return failure(MtpWireError::InvalidArgument);
    uint32_t transaction = 0;
    MtpWireStatus status = send_command(session, kGetObject, &object_handle, 1, &transaction);
    if (!status.ok()) return status;

    uint8_t raw[kMtpContainerHeaderSize]{};
    status = read_exact(session, raw, sizeof(raw));
    if (!status.ok()) { session->poisoned = 1; return status; }
    MtpContainerHeader data{};
    if (!decode_mtp_container_header(raw, sizeof(raw), data, 0xffffffffu) ||
        data.transaction_id != transaction) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    if (data.type == MtpContainerType::Response) {
        // Device rejected GetObject before opening a data phase.
        if (data.length < kMtpContainerHeaderSize ||
            data.length > kMtpContainerHeaderSize + 20 ||
            ((data.length - kMtpContainerHeaderSize) % 4) != 0) {
            session->poisoned = 1;
            return failure(MtpWireError::ProtocolError);
        }
        uint8_t params[20]{};
        const size_t bytes = data.length - kMtpContainerHeaderSize;
        if (bytes) status = read_exact(session, params, bytes);
        if (!status.ok()) { session->poisoned = 1; return status; }
        MtpResponse rejected{};
        if (!decode_mtp_response(raw, sizeof(raw), params, bytes, transaction,
                                 session->max_container_size, rejected)) {
            session->poisoned = 1;
            return failure(MtpWireError::ProtocolError);
        }
        return failure(MtpWireError::ProtocolError);
    }
    if (data.type != MtpContainerType::Data || data.code != kGetObject ||
        data.length < kMtpContainerHeaderSize) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }

    status = stream_in_payload(session, data.length - kMtpContainerHeaderSize,
                               sink, sink_context, is_cancelled, cancel_context);
    if (!status.ok()) { session->poisoned = 1; return status; }
    // If cancellation arrives after the final payload byte, still consume the
    // device response to keep the session synchronized. The caller can then
    // safely issue DeleteObject instead of leaving an orphaned partial object.
    const bool cancelled_after_payload =
        is_cancelled && is_cancelled(cancel_context);
    MtpWireDataResponse response{};
    status = read_response(session, transaction, &response);
    if (!status.ok()) { session->poisoned = 1; return status; }
    if (response.code != kResponseOk)
        return failure(MtpWireError::ProtocolError);
    if (response.parameter_count != 0) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    if (cancelled_after_payload)
        return failure(MtpWireError::Cancelled);
    return {};
}

MtpWireStatus mtp_wire_send_data(MtpWireSession* session, uint16_t operation,
                                 const uint32_t* parameters, size_t parameter_count,
                                 const uint8_t* data, size_t data_size,
                                 MtpWireDataResponse* response) noexcept {
    if (!session || !session->is_open || (data_size && !data) ||
        data_size > 0xffffffffu - kMtpContainerHeaderSize ||
        data_size + kMtpContainerHeaderSize > session->max_container_size)
        return failure(MtpWireError::InvalidArgument);
    uint32_t transaction = 0;
    MtpWireStatus status = send_command(session, operation, parameters,
                                        parameter_count, &transaction);
    if (!status.ok()) return status;

    uint8_t header[kMtpContainerHeaderSize]{};
    MtpContainerHeader data_header{
        static_cast<uint32_t>(data_size + kMtpContainerHeaderSize),
        MtpContainerType::Data, operation, transaction
    };
    if (!encode_mtp_container_header(data_header, header, sizeof(header),
                                     session->max_container_size)) {
        session->poisoned = 1;
        return failure(MtpWireError::InvalidArgument);
    }
    status = write_exact(session, header, sizeof(header));
    if (status.ok() && data_size) status = write_exact(session, data, data_size);
    if (!status.ok()) { session->poisoned = 1; return status; }
    status = read_response(session, transaction, response);
    if (!status.ok()) session->poisoned = 1;
    return status;
}

MtpWireStatus mtp_wire_delete_object(MtpWireSession* session,
                                     uint32_t object_handle) noexcept {
    if (!session || !session->is_open || object_handle == 0)
        return failure(MtpWireError::InvalidArgument);
    uint32_t transaction = 0;
    MtpWireStatus status = send_command(session, kDeleteObject, &object_handle, 1,
                                        &transaction);
    if (!status.ok()) return status;
    MtpWireDataResponse response{};
    status = read_response(session, transaction, &response);
    if (!status.ok()) {
        session->poisoned = 1;
        return status;
    }
    // DeleteObject is idempotent for recovery: an invalid handle means the
    // target object is already absent, which is the desired cleanup state.
    // Both successful and idempotent responses have no response parameters.
    if (response.code == kResponseInvalidObjectHandle ||
        response.code == kResponseOk) {
        if (response.parameter_count != 0) {
            session->poisoned = 1;
            return failure(MtpWireError::ProtocolError);
        }
        return {};
    }
    return failure(MtpWireError::ProtocolError);
}

MtpWireStatus mtp_wire_send_object_stream(MtpWireSession* session,
                                          uint64_t object_size,
                                          MtpWireDataSource source,
                                          void* source_context,
                                          MtpWireCancelCheck is_cancelled,
                                          void* cancel_context,
                                          MtpWireProgress progress,
                                          void* progress_context) noexcept {
    if (!session || !session->is_open || !source ||
        object_size > static_cast<uint64_t>(0xffffffffu) - kMtpContainerHeaderSize)
        return failure(MtpWireError::InvalidArgument);
    uint32_t transaction = 0;
    MtpWireStatus status = send_command(session, kSendObject, nullptr, 0, &transaction);
    if (!status.ok()) return status;

    uint8_t header[kMtpContainerHeaderSize]{};
    MtpContainerHeader data_header{
        static_cast<uint32_t>(object_size + kMtpContainerHeaderSize),
        MtpContainerType::Data, kSendObject, transaction
    };
    if (!encode_mtp_container_header(data_header, header, sizeof(header),
                                     0xffffffffu)) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    status = write_exact(session, header, sizeof(header));
    if (!status.ok()) { session->poisoned = 1; return status; }

    uint8_t chunk[kChunkSize];
    uint64_t remaining = object_size;
    while (remaining) {
        if (is_cancelled && is_cancelled(cancel_context)) {
            session->poisoned = 1;
            return failure(MtpWireError::Cancelled);
        }
        const size_t capacity = remaining < sizeof(chunk)
            ? static_cast<size_t>(remaining) : sizeof(chunk);
        size_t produced = 0;
        const int error = source(source_context, chunk, capacity, &produced);
        if (error) {
            session->poisoned = 1;
            return failure(MtpWireError::SourceError, error);
        }
        if (produced == 0 || produced > capacity) {
            session->poisoned = 1;
            return failure(MtpWireError::SourceError);
        }
        status = write_exact(session, chunk, produced);
        if (!status.ok()) { session->poisoned = 1; return status; }
        remaining -= produced;
        if (progress) progress(progress_context, object_size - remaining, object_size);
    }

    // Cancellation after the final payload byte is safe to report only
    // after consuming the response, which keeps the session reusable.
    const bool cancelled_after_payload =
        is_cancelled && is_cancelled(cancel_context);
    MtpWireDataResponse response{};
    status = read_response(session, transaction, &response);
    if (!status.ok()) { session->poisoned = 1; return status; }
    if (response.code != kResponseOk)
        return failure(MtpWireError::ProtocolError);
    if (response.parameter_count != 0) {
        session->poisoned = 1;
        return failure(MtpWireError::ProtocolError);
    }
    if (cancelled_after_payload)
        return failure(MtpWireError::Cancelled);
    return {};
}

} // namespace mtp_explorer
