#include "mtp_explorer/mtp_usb_fs_transport.hpp"

#include <cerrno>
#include <limits>
#include <string>

namespace mtp_explorer {

Status MtpUsbFsTransportContext::map_error(int error, const char* direction) {
    const ErrorCode code =
        error == ETIMEDOUT ? ErrorCode::Timeout :
        (error == ENODEV || error == ENXIO || error == ENOTCONN || error == EBADF)
            ? ErrorCode::NotConnected :
        (error == EACCES || error == EPERM) ? ErrorCode::PermissionDenied :
        error == ECANCELED ? ErrorCode::Cancelled :
        error == EINVAL ? ErrorCode::InvalidArgument : ErrorCode::IoError;
    return Status::failure(code, std::string("USB bulk ") + direction +
                          " failed (errno " + std::to_string(error) + ")");
}

Status MtpUsbFsTransportContext::write_callback(void* opaque,
                                                 const std::uint8_t* data,
                                                 std::size_t size,
                                                 std::size_t& transferred) {
    transferred = 0;
    if (!opaque || (size != 0 && !data) ||
        size > std::numeric_limits<std::uint32_t>::max())
        return Status::failure(ErrorCode::InvalidArgument,
                               "USB bulk OUT arguments are invalid");
    auto& self = *static_cast<MtpUsbFsTransportContext*>(opaque);
    if (size == 0) return Status::success();
    if (!self.ops_.bulk_write)
        return Status::failure(ErrorCode::NotConnected,
                               "USB bulk OUT operation is unavailable");
    std::uint32_t actual = 0;
    const int error = self.ops_.bulk_write(self.ops_.context, data,
        static_cast<std::uint32_t>(size), self.timeout_ms_, &actual);
    if (error != 0) return map_error(error, "OUT");
    if (actual > size)
        return Status::failure(ErrorCode::IoError,
                               "USB bulk OUT returned an oversized transfer");
    transferred = actual;
    return Status::success();
}

Status MtpUsbFsTransportContext::read_callback(void* opaque,
                                                std::uint8_t* data,
                                                std::size_t size,
                                                std::size_t& transferred) {
    transferred = 0;
    if (!opaque || (size != 0 && !data) ||
        size > std::numeric_limits<std::uint32_t>::max())
        return Status::failure(ErrorCode::InvalidArgument,
                               "USB bulk IN arguments are invalid");
    auto& self = *static_cast<MtpUsbFsTransportContext*>(opaque);
    if (size == 0) return Status::success();
    if (!self.ops_.bulk_read)
        return Status::failure(ErrorCode::NotConnected,
                               "USB bulk IN operation is unavailable");
    std::uint32_t actual = 0;
    const int error = self.ops_.bulk_read(self.ops_.context, data,
        static_cast<std::uint32_t>(size), self.timeout_ms_, &actual);
    if (error != 0) return map_error(error, "IN");
    if (actual > size)
        return Status::failure(ErrorCode::IoError,
                               "USB bulk IN returned an oversized transfer");
    transferred = actual;
    return Status::success();
}

} // namespace mtp_explorer
