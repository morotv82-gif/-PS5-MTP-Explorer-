#pragma once

#include "mtp_explorer/file_transfer.hpp"
#include "mtp_explorer/mtp_object_info_upload.hpp"
#include "mtp_explorer/mtp_session.hpp"

namespace mtp_explorer {

// Android MTP object -> PS5-side atomic writer.
Status download_mtp_object(MtpSession& session, std::uint32_t object_handle,
                           AtomicFileWriter& destination,
                           const std::string& relative_path,
                           std::uint64_t expected_size,
                           bool replace_existing,
                           CancelCheck cancel_check = nullptr,
                           void* cancel_context = nullptr,
                           TransferProgress progress = nullptr,
                           void* progress_context = nullptr);

// PS5-side reader -> Android MTP object. upload.filename is the remote name;
// the source is streamed and must contain exactly upload.size_bytes bytes.
Status upload_file_to_mtp(MtpSession& session, FileReader& source,
                          const MtpObjectInfoUpload& upload,
                          std::uint32_t& created_object_handle,
                          CancelCheck cancel_check = nullptr,
                          void* cancel_context = nullptr,
                          TransferProgress progress = nullptr,
                          void* progress_context = nullptr);

} // namespace mtp_explorer
