#pragma once

#include "mtp_explorer/mtp_container.hpp"
#include "mtp_explorer/mtp_response.hpp"

#include <stddef.h>
#include <stdint.h>

namespace mtp_explorer {

enum class MtpWireError : uint8_t {
    None = 0,
    InvalidArgument,
    NotConnected,
    IoError,
    ProtocolError,
    Cancelled,
    SinkError,
    SourceError,
    OutputTooSmall,
    MalformedDataset
};

struct MtpWireStatus {
    MtpWireError error{MtpWireError::None};
    int system_error{0};
    bool ok() const noexcept { return error == MtpWireError::None; }
};

struct MtpWireTransport {
    void* context{nullptr};
    int (*bulk_write)(void*, const uint8_t*, uint32_t, uint32_t*){nullptr};
    int (*bulk_read)(void*, uint8_t*, uint32_t, uint32_t*){nullptr};
};

struct MtpWireDataResponse {
    uint16_t code{0};
    uint32_t parameters[5]{};
    size_t parameter_count{0};
};

using MtpWireDataSink = int (*)(void*, const uint8_t*, size_t);
using MtpWireDataSource = int (*)(void*, uint8_t*, size_t, size_t*);
using MtpWireCancelCheck = int (*)(void*);
using MtpWireProgress = void (*)(void*, uint64_t transferred, uint64_t total);

struct MtpWireSession {
    MtpWireTransport transport{};
    uint32_t max_container_size{kDefaultMaxMtpContainerSize};
    uint32_t next_transaction_id{0};
    uint8_t is_open{0};
    uint8_t poisoned{0};
};

// Pull-based GetObject reader. The session remains occupied until the final
// response is consumed; abandoning an active reader poisons the session.
struct MtpWireObjectRead {
    MtpWireSession* session{nullptr};
    uint32_t transaction_id{0};
    uint32_t remaining_bytes{0};
    uint8_t active{0};
};

// Allocation-free MTP transaction engine. All payload memory is supplied by
// the caller through bounded sink/source callbacks.
void mtp_wire_session_init(MtpWireSession* session, MtpWireTransport transport,
                           uint32_t max_container_size = kDefaultMaxMtpContainerSize) noexcept;
void mtp_wire_session_transport_lost(MtpWireSession* session) noexcept;
MtpWireStatus mtp_wire_session_open(MtpWireSession* session) noexcept;
MtpWireStatus mtp_wire_session_close(MtpWireSession* session) noexcept;
MtpWireStatus mtp_wire_get_data(MtpWireSession* session, uint16_t operation,
                                const uint32_t* parameters, size_t parameter_count,
                                MtpWireDataSink sink, void* sink_context,
                                MtpWireDataResponse* response) noexcept;
MtpWireStatus mtp_wire_object_read_begin(MtpWireSession* session, uint32_t object_handle,
                                         MtpWireObjectRead* reader) noexcept;
MtpWireStatus mtp_wire_object_read(MtpWireObjectRead* reader, uint8_t* output,
                                   size_t capacity, size_t* bytes_read) noexcept;
MtpWireStatus mtp_wire_object_read_finish(MtpWireObjectRead* reader) noexcept;
void mtp_wire_object_read_abort(MtpWireObjectRead* reader) noexcept;
MtpWireStatus mtp_wire_get_object_stream(MtpWireSession* session,
                                         uint32_t object_handle,
                                         MtpWireDataSink sink, void* sink_context,
                                         MtpWireCancelCheck is_cancelled = nullptr,
                                         void* cancel_context = nullptr) noexcept;
MtpWireStatus mtp_wire_send_data(MtpWireSession* session, uint16_t operation,
                                 const uint32_t* parameters, size_t parameter_count,
                                 const uint8_t* data, size_t data_size,
                                 MtpWireDataResponse* response) noexcept;
// Deletes an MTP object by handle. Used to remove an incomplete object after
// a failed SendObject transaction when the session remains synchronized.
MtpWireStatus mtp_wire_delete_object(MtpWireSession* session,
                                     uint32_t object_handle) noexcept;
MtpWireStatus mtp_wire_send_object_stream(MtpWireSession* session,
                                          uint64_t object_size,
                                          MtpWireDataSource source,
                                          void* source_context,
                                          MtpWireCancelCheck is_cancelled = nullptr,
                                          void* cancel_context = nullptr,
                                          MtpWireProgress progress = nullptr,
                                          void* progress_context = nullptr) noexcept;

} // namespace mtp_explorer
