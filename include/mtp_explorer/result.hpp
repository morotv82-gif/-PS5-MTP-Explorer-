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
    // The operation took effect, but a post-publication durability or cleanup
    // step failed. Callers must not retry it as an unpublished write.
    CompletedWithWarning
};

struct Status {
    ErrorCode code{ErrorCode::None};
    std::string message;
    // True only when the operation's externally visible side effect is known
    // to have been published. Cancellation must not relabel it as uncommitted.
    bool side_effect_committed{false};

    bool ok() const noexcept {
        return code == ErrorCode::None || code == ErrorCode::CompletedWithWarning;
    }

    static Status success() { return {}; }
    static Status failure(ErrorCode code, std::string message) {
        return {code, std::move(message), false};
    }
    static Status completed_with_warning(std::string message) {
        return {ErrorCode::CompletedWithWarning, std::move(message), true};
    }
};

} // namespace mtp_explorer
