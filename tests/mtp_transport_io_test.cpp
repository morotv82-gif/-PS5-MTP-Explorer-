#include "mtp_explorer/mtp_transport_io.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

using namespace mtp_explorer;

struct ScriptedTransport {
    std::array<std::uint8_t, 16> source{};
    std::array<std::uint8_t, 16> destination{};
    std::size_t read_offset{0};
    std::size_t write_offset{0};
    std::size_t max_read{2};
    std::size_t max_write{3};
    bool zero_progress{false};
    bool oversized_progress{false};
    bool fail{false};
};

static Status scripted_write(void* context, const std::uint8_t* data,
                             std::size_t size, std::size_t& transferred) {
    auto& state = *static_cast<ScriptedTransport*>(context);
    if (state.fail) return Status::failure(ErrorCode::Timeout, "scripted write failure");
    if (state.zero_progress) { transferred = 0; return Status::success(); }
    if (state.oversized_progress) { transferred = size + 1; return Status::success(); }
    transferred = size < state.max_write ? size : state.max_write;
    for (std::size_t i = 0; i < transferred; ++i)
        state.destination[state.write_offset + i] = data[i];
    state.write_offset += transferred;
    return Status::success();
}

static Status scripted_read(void* context, std::uint8_t* data,
                            std::size_t size, std::size_t& transferred) {
    auto& state = *static_cast<ScriptedTransport*>(context);
    if (state.fail) return Status::failure(ErrorCode::Timeout, "scripted read failure");
    if (state.zero_progress) { transferred = 0; return Status::success(); }
    if (state.oversized_progress) { transferred = size + 1; return Status::success(); }
    transferred = size < state.max_read ? size : state.max_read;
    for (std::size_t i = 0; i < transferred; ++i)
        data[i] = state.source[state.read_offset + i];
    state.read_offset += transferred;
    return Status::success();
}

int main() {
    ScriptedTransport state;
    for (std::size_t i = 0; i < state.source.size(); ++i)
        state.source[i] = static_cast<std::uint8_t>(i + 1);
    const MtpTransport transport{&state, scripted_write, scripted_read};
    const MtpTransportIO io(transport);

    std::array<std::uint8_t, 11> read_buffer{};
    assert(io.read_all(read_buffer.data(), read_buffer.size()).ok());
    assert(state.read_offset == read_buffer.size());
    for (std::size_t i = 0; i < read_buffer.size(); ++i)
        assert(read_buffer[i] == state.source[i]);

    std::array<std::uint8_t, 13> write_buffer{};
    for (std::size_t i = 0; i < write_buffer.size(); ++i)
        write_buffer[i] = static_cast<std::uint8_t>(0xa0 + i);
    assert(io.write_all(write_buffer.data(), write_buffer.size()).ok());
    assert(state.write_offset == write_buffer.size());
    for (std::size_t i = 0; i < write_buffer.size(); ++i)
        assert(state.destination[i] == write_buffer[i]);

    assert(io.read_all(nullptr, 0).ok());
    assert(io.write_all(nullptr, 0).ok());
    assert(io.read_all(nullptr, 1).code == ErrorCode::InvalidArgument);
    assert(io.write_all(nullptr, 1).code == ErrorCode::InvalidArgument);

    ScriptedTransport zero;
    zero.zero_progress = true;
    const MtpTransportIO zero_io(MtpTransport{&zero, scripted_write, scripted_read});
    std::uint8_t byte = 0;
    assert(zero_io.read_all(&byte, 1).code == ErrorCode::IoError);
    assert(zero_io.write_all(&byte, 1).code == ErrorCode::IoError);

    ScriptedTransport oversized;
    oversized.oversized_progress = true;
    const MtpTransportIO oversized_io(
        MtpTransport{&oversized, scripted_write, scripted_read});
    assert(oversized_io.read_all(&byte, 1).code == ErrorCode::IoError);
    assert(oversized_io.write_all(&byte, 1).code == ErrorCode::IoError);

    ScriptedTransport failed;
    failed.fail = true;
    const MtpTransportIO failed_io(
        MtpTransport{&failed, scripted_write, scripted_read});
    assert(failed_io.read_all(&byte, 1).code == ErrorCode::Timeout);
    assert(failed_io.write_all(&byte, 1).code == ErrorCode::Timeout);

    const MtpTransportIO missing(MtpTransport{});
    assert(missing.read_all(&byte, 1).code == ErrorCode::NotConnected);
    assert(missing.write_all(&byte, 1).code == ErrorCode::NotConnected);
    assert(missing.read_all(nullptr, 0).ok());
    assert(missing.write_all(nullptr, 0).ok());
    return 0;
}
