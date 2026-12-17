#pragma once

#include "mtp_explorer/file_entry.hpp"
#include "mtp_explorer/result.hpp"

#include <string>
#include <vector>

namespace mtp_explorer {

class StorageProvider {
public:
    virtual ~StorageProvider() = default;

    virtual Status list_directory(const std::string& path,
                                  std::vector<FileEntry>& entries) = 0;
    virtual Status copy_from_local(const std::string& source_path,
                                   const std::string& destination_path) = 0;
    virtual Status copy_to_local(const std::string& source_path,
                                 const std::string& destination_path) = 0;
};

} // namespace mtp_explorer
