#pragma once

#include "mtp_explorer/mtp_container.hpp"
#include "mtp_explorer/mtp_transport.hpp"
#include "mtp_explorer/file_entry.hpp"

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
constexpr std::uint16_t kMtpResponseOk = 0x2001;

using MtpDataSink = Status (*)(void* context, const std::uint8_t* data, std::size_t size);
using MtpCancelCheck = bool (*)(void* context);

class MtpSession {
public:
    explicit MtpSession(MtpTransport transport,
                        std::uint32_t max_container_size =
                            kDefaultMaxMtpContainerSize) noexcept;

    Status open();
    Status close();

    // Executes GetDeviceInfo and returns its complete MTP data-container
    // payload (the 12-byte container header is not included).
    // Streams GetObject in bounded chunks. Sink failure/cancellation abandons the stream and poisons the session.\n    Status get_object_stream(std::uint32_t object_handle, MtpDataSink sink, void* sink_context,\n                             MtpCancelCheck is_cancelled = nullptr, void* cancel_context = nullptr);\n\n    Status get_device_info_data(std::vector<std::uint8_t>& payload);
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
