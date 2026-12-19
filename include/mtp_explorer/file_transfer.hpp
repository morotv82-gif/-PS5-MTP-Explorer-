#pragma once

#include "mtp_explorer/result.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace mtp_explorer {

using CancelCheck = bool (*)(void* context);
using TransferProgress = void (*)(void* context, std::uint64_t transferred,
                                  std::uint64_t total);

// Implementations may return fewer bytes than requested. A successful read
// returning zero means EOF; a successful write returning zero is an I/O error.
class FileReader {
public:
    virtual ~FileReader() = default;
    virtual Status read(std::uint8_t* buffer, std::size_t capacity,
                        std::size_t& bytes_read) = 0;
};

// begin() must create a private temporary destination, not the final path.
// commit() publishes it (prefer atomic rename); abort() discards it.
class AtomicFileWriter {
public:
    virtual ~AtomicFileWriter() = default;
    virtual Status begin(const std::string& relative_path,
                         std::uint64_t expected_size,
                         bool replace_existing) = 0;
    virtual Status write(const std::uint8_t* data, std::size_t size,
                         std::size_t& bytes_written) = 0;
    virtual Status commit() = 0;
    virtual void abort() noexcept = 0;

    // Some destinations stage data locally and perform the actual transfer
    // during commit(). Such writers can defer progress and cancellation to
    // that phase so UI progress reflects bytes sent to the remote endpoint.
    virtual bool reports_commit_progress() const noexcept { return false; }
    virtual void set_transfer_callbacks(CancelCheck, void*, TransferProgress,
                                         void*) noexcept {}
};

// Copies exactly expected_size bytes using bounded memory and partial-I/O
// loops. The writer is aborted on every failure after begin() succeeds.
Status copy_stream(FileReader& source, AtomicFileWriter& destination,
                   const std::string& relative_path,
                   std::uint64_t expected_size, bool replace_existing,
                   CancelCheck cancel_check = nullptr,
                   void* cancel_context = nullptr,
                   TransferProgress progress = nullptr,
                   void* progress_context = nullptr);

} // namespace mtp_explorer
