#include "mtp_explorer/mtp_session.hpp"
#include "mtp_explorer/mtp_object_info.hpp"
#include "mtp_explorer/mtp_object_info_upload.hpp"
#include "mtp_explorer/mtp_response.hpp"

#include <array>
#include <limits>

namespace mtp_explorer {
namespace {

void put_u32(std::uint8_t* p, std::uint32_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
    p[2] = static_cast<std::uint8_t>(v >> 16);
    p[3] = static_cast<std::uint8_t>(v >> 24);
}

std::uint32_t get_u32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

Status protocol_error(const char* message) {
    return Status::failure(ErrorCode::ProtocolError, message);
}

} // namespace

MtpSession::MtpSession(MtpTransport transport,
                       std::uint32_t max_container_size) noexcept
    : transport_(transport), max_container_size_(max_container_size) {}

Status MtpSession::write_all(const std::uint8_t* data, std::size_t size) {
    if (!transport_.bulk_write) {
        return Status::failure(ErrorCode::NotConnected, "MTP bulk OUT callback is missing");
    }
    std::size_t offset = 0;
    while (offset < size) {
        std::size_t done = 0;
        Status s = transport_.bulk_write(transport_.context, data + offset,
                                         size - offset, done);
        if (!s.ok()) return s;
        if (done == 0 || done > size - offset) {
            return Status::failure(ErrorCode::IoError, "MTP bulk OUT made invalid progress");
        }
        offset += done;
    }
    return Status::success();
}

Status MtpSession::read_all(std::uint8_t* data, std::size_t size) {
    if (!transport_.bulk_read) {
        return Status::failure(ErrorCode::NotConnected, "MTP bulk IN callback is missing");
    }
    std::size_t offset = 0;
    while (offset < size) {
        std::size_t done = 0;
        Status s = transport_.bulk_read(transport_.context, data + offset,
                                        size - offset, done);
        if (!s.ok()) return s;
        if (done == 0 || done > size - offset) {
            return Status::failure(ErrorCode::IoError, "MTP bulk IN made invalid progress");
        }
        offset += done;
    }
    return Status::success();
}

Status MtpSession::transact(std::uint16_t operation,
                            const std::uint32_t* parameters,
                            std::size_t parameter_count,
                            std::uint16_t& response_code,
                            std::vector<std::uint32_t>& response_parameters,
                            std::vector<std::uint8_t>* data_in) {
    if (poisoned_) return protocol_error("MTP session is desynchronized");
    if (parameter_count > 5 || (parameter_count != 0 && parameters == nullptr)) {
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP parameter list");
    }
    if (data_in) data_in->clear();
    if (next_transaction_id_ == std::numeric_limits<std::uint32_t>::max()) {
        poisoned_ = true;
        return protocol_error("MTP transaction ID exhausted");
    }

    const std::uint32_t transaction = next_transaction_id_++;
    const std::uint32_t command_length =
        static_cast<std::uint32_t>(kMtpContainerHeaderSize + parameter_count * 4);
    std::array<std::uint8_t, kMtpContainerHeaderSize + 20> command{};
    MtpContainerHeader command_header{
        command_length, MtpContainerType::Command, operation, transaction
    };
    if (!encode_mtp_container_header(command_header, command.data(), command.size(),
                                     max_container_size_)) {
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP command header");
    }
    for (std::size_t i = 0; i < parameter_count; ++i) {
        put_u32(command.data() + kMtpContainerHeaderSize + i * 4, parameters[i]);
    }

    Status s = write_all(command.data(), command_length);
    if (!s.ok()) {
        poisoned_ = true;
        return s;
    }

    // A successful data-in operation returns Data then Response. An error
    // may return Response directly, without a Data container.
    std::array<std::uint8_t, kMtpContainerHeaderSize> raw_header{};
    s = read_all(raw_header.data(), raw_header.size());
    if (!s.ok()) {
        poisoned_ = true;
        return s;
    }

    MtpContainerHeader first_header{};
    if (!decode_mtp_container_header(raw_header.data(), raw_header.size(),
                                     first_header, max_container_size_) ||
        first_header.transaction_id != transaction) {
        poisoned_ = true;
        return protocol_error("Malformed or mismatched first MTP container");
    }

    if (data_in && first_header.type == MtpContainerType::Data) {
        if (first_header.code != operation) {
            poisoned_ = true;
            return protocol_error("MTP data container operation does not match command");
        }
        const std::size_t payload_size =
            static_cast<std::size_t>(first_header.length - kMtpContainerHeaderSize);
        data_in->resize(payload_size);
        if (payload_size != 0) {
            s = read_all(data_in->data(), payload_size);
            if (!s.ok()) {
                data_in->clear();
                poisoned_ = true;
                return s;
            }
        }
        s = read_all(raw_header.data(), raw_header.size());
        if (!s.ok()) {
            poisoned_ = true;
            return s;
        }
    } else if (first_header.type != MtpContainerType::Response) {
        poisoned_ = true;
        return protocol_error("Expected MTP Data or Response container");
    }

    MtpContainerHeader response{};
    if (!decode_mtp_container_header(raw_header.data(), raw_header.size(),
                                     response, max_container_size_) ||
        response.type != MtpContainerType::Response ||
        response.transaction_id != transaction ||
        response.length < kMtpContainerHeaderSize ||
        ((response.length - kMtpContainerHeaderSize) % 4) != 0 ||
        response.length > kMtpContainerHeaderSize + 20) {
        poisoned_ = true;
        return protocol_error("Malformed or mismatched MTP response");
    }

    const std::size_t count =
        (response.length - kMtpContainerHeaderSize) / 4;
    std::array<std::uint8_t, 20> raw_parameters{};
    if (count != 0) {
        s = read_all(raw_parameters.data(), count * 4);
        if (!s.ok()) {
            poisoned_ = true;
            return s;
        }
    }

    MtpResponse decoded_response{};
    if (!decode_mtp_response(raw_header.data(), raw_header.size(),
                             raw_parameters.data(), count * 4,
                             transaction, max_container_size_, decoded_response)) {
        poisoned_ = true;
        return protocol_error("Cannot decode MTP response parameters");
    }
    response_parameters.assign(decoded_response.parameters,
                                decoded_response.parameters + decoded_response.parameter_count);
    response_code = decoded_response.code;
    return Status::success();
}


Status MtpSession::get_object_stream(std::uint32_t object_handle,
                                     MtpDataSink sink, void* sink_context,
                                     MtpCancelCheck is_cancelled,
                                     void* cancel_context) {
    if (!open_) return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    if (!sink) return Status::failure(ErrorCode::InvalidArgument, "MTP object sink is missing");
    if (poisoned_) return protocol_error("MTP session is desynchronized");
    if (next_transaction_id_ == std::numeric_limits<std::uint32_t>::max()) {
        poisoned_ = true;
        return protocol_error("MTP transaction ID exhausted");
    }

    const std::uint32_t transaction = next_transaction_id_++;
    std::array<std::uint8_t, kMtpContainerHeaderSize + 4> command{};
    const MtpContainerHeader command_header{
        static_cast<std::uint32_t>(command.size()), MtpContainerType::Command,
        kMtpOpGetObject, transaction
    };
    if (!encode_mtp_container_header(command_header, command.data(), command.size(),
                                     max_container_size_)) {
        return Status::failure(ErrorCode::InvalidArgument, "Invalid MTP command header");
    }
    put_u32(command.data() + kMtpContainerHeaderSize, object_handle);
    Status s = write_all(command.data(), command.size());
    if (!s.ok()) { poisoned_ = true; return s; }

    std::array<std::uint8_t, kMtpContainerHeaderSize> raw{};
    s = read_all(raw.data(), raw.size());
    if (!s.ok()) { poisoned_ = true; return s; }
    MtpContainerHeader data{};
    if (!decode_mtp_container_header(raw.data(), raw.size(), data,
                                     std::numeric_limits<std::uint32_t>::max()) ||
        data.transaction_id != transaction) {
        poisoned_ = true;
        return protocol_error("Malformed or mismatched GetObject container");
    }
    if (data.type == MtpContainerType::Response) {
        if (data.length > kMtpContainerHeaderSize + 20 ||
            ((data.length - kMtpContainerHeaderSize) % 4) != 0) {
            poisoned_ = true;
            return protocol_error("Malformed direct GetObject response");
        }
        const std::size_t parameter_bytes = data.length - kMtpContainerHeaderSize;
        std::array<std::uint8_t, 20> error_parameters{};
        if (parameter_bytes != 0) {
            s = read_all(error_parameters.data(), parameter_bytes);
            if (!s.ok()) { poisoned_ = true; return s; }
        }
        MtpResponse error_response{};
        if (!decode_mtp_response(raw.data(), raw.size(), error_parameters.data(),
                                 parameter_bytes, transaction, max_container_size_,
                                 error_response)) {
            poisoned_ = true;
            return protocol_error("Malformed direct GetObject response parameters");
        }
        return error_response.code == kMtpResponseOk
            ? protocol_error("GetObject returned success without data")
            : protocol_error("Android device rejected GetObject");
    }
    if (data.type != MtpContainerType::Data || data.code != kMtpOpGetObject) {
        poisoned_ = true;
        return protocol_error("Invalid GetObject data container");
    }

    // Standard MTP container length is uint32; no non-standard 64-bit extension.
    std::uint32_t remaining = data.length - static_cast<std::uint32_t>(kMtpContainerHeaderSize);
    std::array<std::uint8_t, 16 * 1024> chunk{};
    while (remaining != 0) {
        if (is_cancelled && is_cancelled(cancel_context)) {
            poisoned_ = true;
            return Status::failure(ErrorCode::Cancelled, "GetObject cancelled; stream abandoned");
        }
        const std::size_t count = remaining < chunk.size()
            ? static_cast<std::size_t>(remaining) : chunk.size();
        s = read_all(chunk.data(), count);
        if (!s.ok()) { poisoned_ = true; return s; }
        s = sink(sink_context, chunk.data(), count);
        if (!s.ok()) { poisoned_ = true; return s; }
        remaining -= static_cast<std::uint32_t>(count);
    }

    s = read_all(raw.data(), raw.size());
    if (!s.ok()) { poisoned_ = true; return s; }
    MtpContainerHeader response{};
    if (!decode_mtp_container_header(raw.data(), raw.size(), response, max_container_size_) ||
        response.type != MtpContainerType::Response ||
        response.transaction_id != transaction ||
        response.length < kMtpContainerHeaderSize ||
        response.length > kMtpContainerHeaderSize + 20 ||
        ((response.length - kMtpContainerHeaderSize) % 4) != 0) {
        poisoned_ = true;
        return protocol_error("Malformed GetObject response");
    }
    const std::size_t parameter_bytes = response.length - kMtpContainerHeaderSize;
    std::array<std::uint8_t, 20> params{};
    if (parameter_bytes != 0) {
        s = read_all(params.data(), parameter_bytes);
        if (!s.ok()) { poisoned_ = true; return s; }
    }
    MtpResponse decoded_response{};
    if (!decode_mtp_response(raw.data(), raw.size(), params.data(), parameter_bytes,
                             transaction, max_container_size_, decoded_response)) {
        poisoned_ = true;
        return protocol_error("Cannot decode GetObject response parameters");
    }
    if (decoded_response.code != kMtpResponseOk) {
        return protocol_error("Android device rejected GetObject after data phase");
    }
    return Status::success();
}


namespace {
Status read_mtp_response(MtpTransport& transport, std::uint32_t max_size,
                         std::uint32_t transaction, std::uint16_t& response_code,
                         std::vector<std::uint32_t>& parameters) {
    if (!transport.bulk_read)
        return Status::failure(ErrorCode::NotConnected, "MTP bulk IN callback is missing");
    std::array<std::uint8_t, 12> raw{};
    std::size_t offset = 0;
    while (offset < raw.size()) {
        std::size_t done = 0;
        Status s = transport.bulk_read(transport.context, raw.data() + offset,
                                       raw.size() - offset, done);
        if (!s.ok()) return s;
        if (done == 0 || done > raw.size() - offset)
            return Status::failure(ErrorCode::IoError, "Invalid MTP response read progress");
        offset += done;
    }
    MtpContainerHeader h{};
    if (!decode_mtp_container_header(raw.data(), raw.size(), h, max_size) ||
        h.type != MtpContainerType::Response || h.transaction_id != transaction ||
        h.length < 12 || h.length > 32 || ((h.length - 12) % 4) != 0)
        return Status::failure(ErrorCode::ProtocolError, "Malformed MTP data-out response");
    const std::size_t count = (h.length - 12) / 4;
    std::array<std::uint8_t, 20> p{};
    offset = 0;
    while (offset < count * 4) {
        std::size_t done = 0;
        Status s = transport.bulk_read(transport.context, p.data() + offset,
                                       count * 4 - offset, done);
        if (!s.ok()) return s;
        if (done == 0 || done > count * 4 - offset)
            return Status::failure(ErrorCode::IoError, "Invalid MTP response parameter read");
        offset += done;
    }
    MtpResponse decoded_response{};
    if (!decode_mtp_response(raw.data(), raw.size(), p.data(), count * 4,
                             transaction, max_size, decoded_response))
        return Status::failure(ErrorCode::ProtocolError, "Cannot decode MTP data-out response");
    parameters.assign(decoded_response.parameters,
                      decoded_response.parameters + decoded_response.parameter_count);
    response_code = decoded_response.code;
    return Status::success();
}
}

Status MtpSession::send_object_info_data(std::uint32_t storage_id,
                                         std::uint32_t parent_object,
                                         const std::uint8_t* dataset,
                                         std::size_t dataset_size,
                                         std::vector<std::uint32_t>& response_parameters) {
    if (!open_) return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    if (!dataset || dataset_size == 0 || max_container_size_ < 12 ||
        dataset_size > max_container_size_ - 12 ||
        dataset_size > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max() - 12))
        return Status::failure(ErrorCode::InvalidArgument, "Invalid SendObjectInfo dataset size");
    if (poisoned_ || next_transaction_id_ == std::numeric_limits<std::uint32_t>::max())
        return protocol_error("MTP session unavailable for SendObjectInfo");
    const std::uint32_t tx = next_transaction_id_++;
    std::array<std::uint8_t, 20> command{};
    MtpContainerHeader ch{20, MtpContainerType::Command, kMtpOpSendObjectInfo, tx};
    if (!encode_mtp_container_header(ch, command.data(), command.size(), max_container_size_)) {
        poisoned_ = true; return protocol_error("Cannot encode SendObjectInfo command");
    }
    put_u32(command.data()+12, storage_id);
    put_u32(command.data()+16, parent_object);
    Status s = write_all(command.data(), command.size());
    if (!s.ok()) { poisoned_ = true; return s; }

    std::vector<std::uint8_t> data_header(12);
    MtpContainerHeader dh{static_cast<std::uint32_t>(12) + static_cast<std::uint32_t>(dataset_size),
                          MtpContainerType::Data, kMtpOpSendObjectInfo, tx};
    if (!encode_mtp_container_header(dh, data_header.data(), data_header.size(),
                                     std::numeric_limits<std::uint32_t>::max())) {
        poisoned_ = true; return protocol_error("Cannot encode SendObjectInfo data header");
    }
    s = write_all(data_header.data(), data_header.size());
    if (s.ok()) s = write_all(dataset, dataset_size);
    if (!s.ok()) { poisoned_ = true; return s; }
    std::uint16_t response = 0;
    s = read_mtp_response(transport_, max_container_size_, tx, response, response_parameters);
    if (!s.ok()) { poisoned_ = true; return s; }
    if (response != kMtpResponseOk)
        return protocol_error("Android device rejected SendObjectInfo");
    return Status::success();
}


Status MtpSession::upload_object(const MtpObjectInfoUpload& upload,
                                 MtpDataSource source, void* source_context,
                                 std::uint32_t& object_handle,
                                 MtpCancelCheck is_cancelled,
                                 void* cancel_context) {
    object_handle = 0;
    if (!open_)
        return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    if (!source)
        return Status::failure(ErrorCode::InvalidArgument, "MTP upload source is missing");

    std::vector<std::uint8_t> dataset;
    Status s = build_mtp_object_info_dataset(upload, dataset);
    if (!s.ok()) return s;

    std::vector<std::uint32_t> parameters;
    s = send_object_info_data(upload.storage_id, upload.parent_object,
                              dataset.data(), dataset.size(), parameters);
    if (!s.ok()) return s;
    if (parameters.size() != 3 ||
        parameters[0] != upload.storage_id ||
        parameters[1] != upload.parent_object ||
        parameters[2] == 0 ||
        parameters[2] == std::numeric_limits<std::uint32_t>::max()) {
        poisoned_ = true;
        return protocol_error("SendObjectInfo returned invalid storage, parent, or object handle");
    }

    object_handle = parameters[2];
    s = send_object_stream(upload.size_bytes, source, source_context,
                           is_cancelled, cancel_context);
    if (!s.ok()) return s;
    return Status::success();
}

Status MtpSession::send_object_stream(std::uint64_t object_size,
                                      MtpDataSource source, void* source_context,
                                      MtpCancelCheck is_cancelled,
                                      void* cancel_context) {
    if (!open_) return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    if (!source) return Status::failure(ErrorCode::InvalidArgument, "MTP object source is missing");
    if (object_size > static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()) - 12)
        return Status::failure(ErrorCode::InvalidArgument, "Object exceeds standard MTP container limit");
    if (poisoned_ || next_transaction_id_ == std::numeric_limits<std::uint32_t>::max())
        return protocol_error("MTP session unavailable for SendObject");
    const std::uint32_t tx = next_transaction_id_++;
    std::array<std::uint8_t, 12> command{};
    MtpContainerHeader ch{12, MtpContainerType::Command, kMtpOpSendObject, tx};
    if (!encode_mtp_container_header(ch, command.data(), command.size(), max_container_size_)) {
        poisoned_ = true; return protocol_error("Cannot encode SendObject command");
    }
    Status s = write_all(command.data(), command.size());
    if (!s.ok()) { poisoned_ = true; return s; }

    MtpContainerHeader dh{static_cast<std::uint32_t>(12 + object_size),
                          MtpContainerType::Data, kMtpOpSendObject, tx};
    if (!encode_mtp_container_header(dh, command.data(), command.size(),
                                     std::numeric_limits<std::uint32_t>::max())) {
        poisoned_ = true; return protocol_error("Cannot encode SendObject data header");
    }
    s = write_all(command.data(), command.size());
    if (!s.ok()) { poisoned_ = true; return s; }

    std::array<std::uint8_t, 16 * 1024> chunk{};
    std::uint64_t remaining = object_size;
    while (remaining != 0) {
        if (is_cancelled && is_cancelled(cancel_context)) {
            poisoned_ = true;
            return Status::failure(ErrorCode::Cancelled, "SendObject cancelled; MTP stream abandoned");
        }
        const std::size_t capacity = remaining < chunk.size()
            ? static_cast<std::size_t>(remaining) : chunk.size();
        std::size_t produced = 0;
        s = source(source_context, chunk.data(), capacity, produced);
        if (!s.ok()) { poisoned_ = true; return s; }
        if (produced == 0 || produced > capacity) {
            poisoned_ = true;
            return Status::failure(ErrorCode::IoError, "MTP source returned invalid chunk length");
        }
        s = write_all(chunk.data(), produced);
        if (!s.ok()) { poisoned_ = true; return s; }
        remaining -= produced;
    }
    std::uint16_t response = 0;
    std::vector<std::uint32_t> parameters;
    s = read_mtp_response(transport_, max_container_size_, tx, response, parameters);
    if (!s.ok()) { poisoned_ = true; return s; }
    if (response != kMtpResponseOk)
        return protocol_error("Android device rejected SendObject");
    return Status::success();
}

Status MtpSession::open() {
    if (open_) return Status::success();
    if (poisoned_) return protocol_error("MTP session cannot be reused after protocol failure");

    std::uint16_t response = 0;
    std::vector<std::uint32_t> parameters;
    const std::uint32_t session_id = 1;
    Status s = transact(kMtpOpOpenSession, &session_id, 1, response, parameters);
    if (!s.ok()) return s;
    if (response != kMtpResponseOk) {
        return protocol_error("Android device rejected OpenSession");
    }
    open_ = true;
    return Status::success();
}

Status MtpSession::close() {
    if (!open_) return Status::success();

    std::uint16_t response = 0;
    std::vector<std::uint32_t> parameters;
    Status s = transact(kMtpOpCloseSession, nullptr, 0, response, parameters);
    if (!s.ok()) return s;
    if (response != kMtpResponseOk) {
        return protocol_error("Android device rejected CloseSession");
    }
    open_ = false;
    return Status::success();
}

Status MtpSession::get_device_info_data(std::vector<std::uint8_t>& payload) {
    if (!open_) {
        return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    }
    std::uint16_t response = 0;
    std::vector<std::uint32_t> parameters;
    Status s = transact(kMtpOpGetDeviceInfo, nullptr, 0, response, parameters, &payload);
    if (!s.ok()) return s;
    if (response != kMtpResponseOk) {
        payload.clear();
        return protocol_error("Android device rejected GetDeviceInfo");
    }
    return Status::success();
}

Status MtpSession::get_storage_ids_data(std::vector<std::uint8_t>& payload) {
    if (!open_) {
        return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    }
    std::uint16_t response = 0;
    std::vector<std::uint32_t> parameters;
    Status s = transact(kMtpOpGetStorageIds, nullptr, 0, response, parameters, &payload);
    if (!s.ok()) return s;
    if (response != kMtpResponseOk) {
        payload.clear();
        return protocol_error("Android device rejected GetStorageIDs");
    }
    return Status::success();
}

Status MtpSession::get_storage_info_data(std::uint32_t storage_id,
                                         std::vector<std::uint8_t>& payload) {
    if (!open_) {
        return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    }
    std::uint16_t response = 0;
    std::vector<std::uint32_t> parameters;
    Status s = transact(kMtpOpGetStorageInfo, &storage_id, 1,
                        response, parameters, &payload);
    if (!s.ok()) return s;
    if (response != kMtpResponseOk) {
        payload.clear();
        return protocol_error("Android device rejected GetStorageInfo");
    }
    return Status::success();
}

Status MtpSession::get_object_handles_data(std::uint32_t storage_id,
                                           std::uint32_t object_format,
                                           std::uint32_t association,
                                           std::vector<std::uint8_t>& payload) {
    if (!open_) {
        return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    }
    const std::uint32_t parameters[] = {storage_id, object_format, association};
    std::uint16_t response = 0;
    std::vector<std::uint32_t> response_parameters;
    Status s = transact(kMtpOpGetObjectHandles, parameters, 3,
                        response, response_parameters, &payload);
    if (!s.ok()) return s;
    if (response != kMtpResponseOk) {
        payload.clear();
        return protocol_error("Android device rejected GetObjectHandles");
    }
    return Status::success();
}

Status MtpSession::get_object_info_data(std::uint32_t object_handle,
                                        std::vector<std::uint8_t>& payload) {
    if (!open_) {
        return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    }
    std::uint16_t response = 0;
    std::vector<std::uint32_t> response_parameters;
    Status s = transact(kMtpOpGetObjectInfo, &object_handle, 1,
                        response, response_parameters, &payload);
    if (!s.ok()) return s;
    if (response != kMtpResponseOk) {
        payload.clear();
        return protocol_error("Android device rejected GetObjectInfo");
    }
    return Status::success();
}

Status MtpSession::list_directory(std::uint32_t storage_id,
                                  std::uint32_t parent_object,
                                  std::vector<FileEntry>& entries) {
    if (!open_) {
        return Status::failure(ErrorCode::InvalidArgument, "Open the MTP session first");
    }
    std::vector<std::uint8_t> handles_payload;
    Status s = get_object_handles_data(storage_id, 0, parent_object, handles_payload);
    if (!s.ok()) return s;

    std::vector<std::uint32_t> handles;
    s = parse_mtp_object_handles(handles_payload.data(), handles_payload.size(), handles);
    if (!s.ok()) return s;

    std::vector<FileEntry> parsed_entries;
    parsed_entries.reserve(handles.size());
    for (const std::uint32_t handle : handles) {
        std::vector<std::uint8_t> info_payload;
        s = get_object_info_data(handle, info_payload);
        if (!s.ok()) return s;

        MtpObjectInfo info;
        s = parse_mtp_object_info(info_payload.data(), info_payload.size(), info);
        if (!s.ok()) return s;
        if (info.storage_id != storage_id || info.parent_object != parent_object) {
            return protocol_error("MTP ObjectInfo does not match requested storage or parent");
        }
        parsed_entries.push_back(make_mtp_file_entry(info, handle));
    }
    entries = std::move(parsed_entries);
    return Status::success();
}

} // namespace mtp_explorer
