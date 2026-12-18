#pragma once
#include "mtp_explorer/file_entry.hpp"
#include "mtp_explorer/filesystem_provider.hpp"
#include "mtp_explorer/result.hpp"
#include <cstddef>
#include <string>
#include <vector>
namespace mtp_explorer {
struct DirectoryCopyLimits {
    std::size_t maximum_depth{32};
    std::size_t maximum_entries{4096};
    std::size_t maximum_file_jobs{1024};
};
struct DirectoryCopyFile {
    std::string source_relative_path;
    FileEntry source_entry;
    std::string destination_relative_path;
};
struct DirectoryCopyPlan {
    std::vector<std::string> destination_directories;
    std::vector<DirectoryCopyFile> files;
    std::size_t skipped_entries{0};
    std::vector<std::string> skip_reasons;
};
// Iterative, bounded, path-preserving preflight. Does not mutate destination.
// Existing directories are reused; file conflicts are renamed, never replaced.
Status plan_directory_copy(
    FileSystemProvider& source_provider, const std::string& source_root_id,
    const std::string& source_directory,
    FileSystemProvider& destination_provider, const std::string& destination_root_id,
    bool destination_root_writable, const std::string& destination_directory,
    const DirectoryCopyLimits& limits, DirectoryCopyPlan& plan,
    CancelCheck cancel_check = nullptr, void* cancel_context = nullptr);
} // namespace mtp_explorer
