#pragma once

#include "mtp_explorer/file_entry.hpp"
#include "mtp_explorer/result.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace mtp_explorer {

struct MtpStorageInfo {
    std::string id;
    std::string description;
    std::uint64_t capacity_bytes{0};
    std::uint64_t free_bytes{0};
};

class MtpProvider {
public:
    virtual ~MtpProvider() = default;

    virtual Status open_session(const std::string& device_id) = 0;
    virtual Status close_session() = 0;
    virtual Status list_storages(std::vector<MtpStorageInfo>& storages) = 0;
    virtual Status list_directory(const std::string& storage_id,
                                  const std::string& parent_object_id,
                                  std::vector<FileEntry>& entries) = 0;

    // Implementations must stream data; large objects must not be buffered wholly in RAM.
    virtual Status read_object(const std::string& storage_id,
                               const std::string& object_id,
                               const std::string& destination_path) = 0;
    virtual Status write_object(const std::string& storage_id,
                                const std::string& parent_object_id,
                                const std::string& source_path,
                                const std::string& object_name) = 0;
};

} // namespace mtp_explorer
