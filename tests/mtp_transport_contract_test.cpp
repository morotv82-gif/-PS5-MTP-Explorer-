#include "mtp_explorer/mtp_session.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

using namespace mtp_explorer;

enum class Fault {
    None,
    ZeroWrite,
    OversizedWrite,
    FailedWrite,
    ZeroRead,
    OversizedRead,
    FailedRead
};

struct FakeTransport {
    Fault fault{Fault::None};
    std::array<std::uint8_t, 12> response{
        12, 0, 0, 0, 3, 0, 1, 0x20, 0, 0, 0, 0
    };
    std::size_t read_offset{0};
};

static Status fake_write(void* opaque, const std::uint8_t*,
                         std::size_t size, std::size_t& transferred) {
    auto& fake = *static_cast<FakeTransport*>(opaque);
    switch (fake.fault) {
    case Fault::ZeroWrite:
        transferred = 0;
        return Status::success();
    case Fault::OversizedWrite:
        transferred = size + 1;
        return Status::success();
    case Fault::FailedWrite:
        transferred = 0;
        return Status::failure(ErrorCode::Timeout, "injected write timeout");
    default:
        transferred = size < 3 ? size : 3;
        return Status::success();
    }
}

static Status fake_read(void* opaque, std::uint8_t* output,
                        std::size_t size, std::size_t& transferred) {
    auto& fake = *static_cast<FakeTransport*>(opaque);
    switch (fake.fault) {
    case Fault::ZeroRead:
        transferred = 0;
        return Status::success();
    case Fault::OversizedRead:
        transferred = size + 1;
        return Status::success();
    case Fault::FailedRead:
        transferred = 0;
        return Status::failure(ErrorCode::Timeout, "injected read timeout");
    default:
        break;
    }

    const std::size_t remaining = fake.response.size() - fake.read_offset;
    transferred = size < remaining ? size : remaining;
    if (transferred > 2) transferred = 2;
    for (std::size_t i = 0; i < transferred; ++i)
        output[i] = fake.response[fake.read_offset + i];
    fake.read_offset += transferred;
    return Status::success();
}

static void expect_write_fault(Fault fault, ErrorCode expected) {
    FakeTransport fake;
    fake.fault = fault;
    MtpSession session(MtpTransport{&fake, fake_write, fake_read});
    const Status result = session.open();
    assert(!result.ok());
    assert(result.code == expected);
    assert(session.is_poisoned());
}

static void expect_read_fault(Fault fault, ErrorCode expected) {
    FakeTransport fake;
    fake.fault = fault;
    MtpSession session(MtpTransport{&fake, fake_write, fake_read});
    const Status result = session.open();
    assert(!result.ok());
    assert(result.code == expected);
    assert(session.is_poisoned());
}

int main() {
    expect_write_fault(Fault::ZeroWrite, ErrorCode::IoError);
    expect_write_fault(Fault::OversizedWrite, ErrorCode::IoError);
    expect_write_fault(Fault::FailedWrite, ErrorCode::Timeout);

    expect_read_fault(Fault::ZeroRead, ErrorCode::IoError);
    expect_read_fault(Fault::OversizedRead, ErrorCode::IoError);
    expect_read_fault(Fault::FailedRead, ErrorCode::Timeout);

    // A transport that reports a short successful transfer remains valid:
    // the session's exact-read/write loops are responsible for completing it.
    FakeTransport partial;
    MtpSession partial_session(MtpTransport{&partial, fake_write, fake_read});
    assert(partial_session.open().ok());
    assert(partial_session.is_open());
    return 0;
}
