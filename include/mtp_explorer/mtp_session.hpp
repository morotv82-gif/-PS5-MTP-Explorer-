#pragma once

#include "mtp_explorer/mtp_container.hpp"
#include "mtp_explorer/mtp_transport.hpp"
#include "mtp_explorer/file_entry.hpp"
#include "mtp_explorer/mtp_object_info_upload.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mtp_explorer {

constexpr std::uint16_t kMtpOpGetDeviceInfo = 0x1001;
constexpr std::uint16_t kMtpOpOpenSession = 0x1002;
constexpr std::uint16_t kMtpOpCloseSession = 0x1003;
constexpr std::uint16_t kMtpOpGetStorageIds = 0x1004;
constexpr std::uint16_t kMtpOpGetStorageInfo = 0x1005;
constexpr std::uint16_t kMtpOpGetObjectHandles = 0x1007;
constexpr std::uint16_t kMtpOpGetObjectInfo = 0x1008;
constexpr std::uint16_t kMtpOpGetObject = 0x1009;
constexpr std::uint16_t kMtpOpSendObjectInfo = 0x100C;
constexpr std::uint16_t kMtpOpSendObject = 0x100D;
constexpr std::uint16_t kMtpResponseOk = 0x2001;

using MtpDataSink = Status (*)(void* context, const std::uint8_t* data, std::size_t size);
using MtpCancelCheck = bool (*)(void* context);
using MtpDataSource = Status (*)(void* context, std::uint8_t* buffer, std::size_t capacity, std::size_t& produced);

class MtpSession {
public:
    explicit MtpSession(MtpTransport transport,
                        std::uint32_t max_container_size =
                            kDefaultMaxMtpContainerSize) noexcept;

    Status open();
    Status close();

    // Call when the underlying transport is physically disconnected or replaced.
    // The current session is permanently invalidated; create a new MtpSession
    // after reconnecting instead of attempting to resume this one.
    void notify_transport_lost() noexcept { open_ = false; poisoned_ = true; }

    // Executes GetDeviceInfo and returns its complete MTP data-container
    // payload (the 12-byte container header is not included).
    // Streams GetObject in bounded chunks. Sink failure/cancellation abandons the stream and poisons the session.
    Status get_object_stream(std::uint32_t object_handle, MtpDataSink sink, void* sink_context,
                             MtpCancelCheck is_cancelled = nullptr, void* cancel_context = nullptr);

    // Sends the SendObjectInfo dataset and returns the device's response parameters.
    Status send_object_info_data(std::uint32_t storage_id, std::uint32_t parent_object,
                                 const std::uint8_t* dataset, std::size_t dataset_size,
                                 std::vector<std::uint32_t>& response_parameters);
    // Sends a known-size object body from a bounded-memory source callback.
    // Uploads metadata then the object body. On body failure, the device may retain
    // the placeholder created by SendObjectInfo; no automatic deletion is attempted.
    // object_handle remains nonzero when SendObjectInfo created that placeholder,
    // even if the subsequent SendObject body transfer fails, so callers can journal it.
    Status upload_object(const MtpObjectInfoUpload& upload, MtpDataSource source,
                         void* source_context, std::uint32_t& object_handle,
                         MtpCancelCheck is_cancelled = nullptr, void* cancel_context = nullptr);
    Status send_object_stream(std::uint64_t object_size, MtpDataSource source,
                              void* source_context, MtpCancelCheck is_cancelled = nullptr,
                              void* cancel_context = nullptr);

    Status get_device_info_data(std::vector<std::uint8_t>& payload);
    Status get_storage_ids_data(std::vector<std::uint8_t>& payload);
    Status get_storage_info_data(std::uint32_t storage_id,
                                 std::vector<std::uint8_t>& payload);
    Status get_object_handles_data(std::uint32_t storage_id,
                                   std::uint32_t object_format,
                                   std::uint32_t association,
                                   std::vector<std::uint8_t>& payload);
    Status get_object_info_data(std::uint32_t object_handle,
                                std::vector<std::uint8_t>& payload);
    Status list_directory(std::uint32_t storage_id, std::uint32_t parent_object,
                          std::vector<FileEntry>& entries);

    bool is_open() const noexcept { return open_; }
    bool is_poisoned() const noexcept { return poisoned_; }
    std::uint32_t next_transaction_id() const noexcept { return next_transaction_id_; }

private:
    Status transact(std::uint16_t operation,
                    const std::uint32_t* parameters,
                    std::size_t parameter_count,
                    std::uint16_t& response_code,
                    std::vector<std::uint32_t>& response_parameters,
                    std::vector<std::uint8_t>* data_in = nullptr);

    Status write_all(const std::uint8_t* data, std::size_t size);
    Status read_all(std::uint8_t* data, std::size_t size);

    MtpTransport transport_;
    std::uint32_t max_container_size_;
    std::uint32_t next_transaction_id_{0};
    bool open_{false};
    bool poisoned_{false};
};

} // namespace mtp_explorer
