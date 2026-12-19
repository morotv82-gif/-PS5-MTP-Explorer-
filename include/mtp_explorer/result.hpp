#pragma once

#include <string>
#include <utility>

namespace mtp_explorer {

enum class ErrorCode {
    None,
    NotImplemented,
    NotConnected,
    PermissionDenied,
    Timeout,
    IoError,
    ProtocolError,
    InvalidArgument,
    Cancelled,
    ResourceLimit,
    NotFound
};

struct Status {
    ErrorCode code{ErrorCode::None};
    std::string message;

    bool ok() const noexcept { return code == ErrorCode::None; }

    static Status success() { return {}; }
    static Status failure(ErrorCode code, std::string message) {
        return {code, std::move(message)};
    }
};

} // namespace mtp_explorer
