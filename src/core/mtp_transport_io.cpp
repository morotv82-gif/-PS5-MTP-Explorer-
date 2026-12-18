#include "mtp_explorer/mtp_transport_io.hpp"

namespace mtp_explorer {

Status MtpTransportIO::write_all(const std::uint8_t* data,
                                 std::size_t size) const {
    if (size != 0 && data == nullptr)
        return Status::failure(ErrorCode::InvalidArgument, "MTP bulk OUT buffer is missing");
    if (size == 0) return Status::success();
    if (!transport_.bulk_write)
        return Status::failure(ErrorCode::NotConnected, "MTP bulk OUT callback is missing");

    std::size_t offset = 0;
    while (offset < size) {
        std::size_t transferred = 0;
        Status status = transport_.bulk_write(transport_.context, data + offset,
                                              size - offset, transferred);
        if (!status.ok()) return status;
        if (transferred == 0 || transferred > size - offset)
            return Status::failure(ErrorCode::IoError, "MTP bulk OUT made invalid progress");
        offset += transferred;
    }
    return Status::success();
}

Status MtpTransportIO::read_all(std::uint8_t* data, std::size_t size) const {
    if (size != 0 && data == nullptr)
        return Status::failure(ErrorCode::InvalidArgument, "MTP bulk IN buffer is missing");
    if (size == 0) return Status::success();
    if (!transport_.bulk_read)
        return Status::failure(ErrorCode::NotConnected, "MTP bulk IN callback is missing");

    std::size_t offset = 0;
    while (offset < size) {
        std::size_t transferred = 0;
        Status status = transport_.bulk_read(transport_.context, data + offset,
                                             size - offset, transferred);
        if (!status.ok()) return status;
        if (transferred == 0 || transferred > size - offset)
            return Status::failure(ErrorCode::IoError, "MTP bulk IN made invalid progress");
        offset += transferred;
    }
    return Status::success();
}

} // namespace mtp_explorer
