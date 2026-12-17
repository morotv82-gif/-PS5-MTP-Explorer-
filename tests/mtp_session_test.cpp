#include "mtp_explorer/mtp_session.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace mtp_explorer;

struct FakeUsb {
    std::vector<std::uint8_t> incoming;
    std::size_t read_offset{0};
    std::vector<std::uint8_t> outgoing;
};

static Status fake_write(void* opaque, const std::uint8_t* data,
                         std::size_t size, std::size_t& transferred) {
    auto& f = *static_cast<FakeUsb*>(opaque);
    const std::size_t chunk = size > 3 ? 3 : size; // exercise partial writes
    f.outgoing.insert(f.outgoing.end(), data, data + chunk);
    transferred = chunk;
    return Status::success();
}

static Status fake_read(void* opaque, std::uint8_t* data,
                        std::size_t size, std::size_t& transferred) {
    auto& f = *static_cast<FakeUsb*>(opaque);
    if (f.read_offset >= f.incoming.size()) {
        transferred = 0;
        return Status::failure(ErrorCode::IoError, "no fake response bytes");
    }
    const std::size_t available = f.incoming.size() - f.read_offset;
    transferred = size < available ? size : available;
    if (transferred > 2) transferred = 2; // exercise partial reads
    for (std::size_t i = 0; i < transferred; ++i) {
        data[i] = f.incoming[f.read_offset + i];
    }
    f.read_offset += transferred;
    return Status::success();
}

static void append_response(FakeUsb& f, std::uint32_t tx) {
    const std::array<std::uint8_t, 12> response{
        12, 0, 0, 0, 3, 0, 1, 0x20,
        static_cast<std::uint8_t>(tx),
        static_cast<std::uint8_t>(tx >> 8),
        static_cast<std::uint8_t>(tx >> 16),
        static_cast<std::uint8_t>(tx >> 24)
    };
    f.incoming.insert(f.incoming.end(), response.begin(), response.end());
}

int main() {
    FakeUsb fake;
    append_response(fake, 0); // OpenSession response
    append_response(fake, 1); // CloseSession response

    MtpTransport transport{&fake, fake_write, fake_read};
    MtpSession session(transport);

    assert(!session.is_open());
    assert(session.open().ok());
    assert(session.is_open());
    assert(session.next_transaction_id() == 1);

    assert(session.close().ok());
    assert(!session.is_open());
    assert(session.next_transaction_id() == 2);

    // Two command containers: OpenSession (one parameter) and CloseSession.
    assert(fake.outgoing.size() == 12 + 4 + 12);
    assert(fake.outgoing[4] == 1 && fake.outgoing[5] == 0);
    assert(fake.outgoing[6] == 2 && fake.outgoing[7] == 0x10);
    assert(fake.outgoing[12] == 1); // session ID = 1
    assert(fake.outgoing[16] == 1 && fake.outgoing[17] == 0);
    assert(fake.outgoing[18] == 3 && fake.outgoing[19] == 0x10);
    return 0;
}
