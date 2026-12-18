#include "mtp_explorer/mtp_usb_fs_transport.hpp"
#include "mtp_explorer/mtp_transport_io.hpp"

#include <array>
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdint>

using namespace mtp_explorer;

struct FakeUsb {
    int read_error{0};
    int write_error{0};
    std::size_t max_chunk{3};
    std::array<std::uint8_t, 16> input{};
    std::size_t input_offset{0};
    std::array<std::uint8_t, 16> output{};
    std::size_t output_size{0};
    std::uint16_t last_timeout{0};
    bool overreport_read{false};
    bool overreport_write{false};
};

static int fake_read(void* opaque, std::uint8_t* data, std::uint32_t size,
                     std::uint16_t timeout, std::uint32_t* transferred) {
    auto& fake = *static_cast<FakeUsb*>(opaque);
    fake.last_timeout = timeout;
    if (fake.read_error) return fake.read_error;
    if (fake.overreport_read) {
        *transferred = size + 1;
        return 0;
    }
    const std::size_t remain = fake.input.size() - fake.input_offset;
    const std::size_t count = size < remain ? size : remain;
    *transferred = count < fake.max_chunk ? count : fake.max_chunk;
    for (std::size_t i = 0; i < *transferred; ++i)
        data[i] = fake.input[fake.input_offset + i];
    fake.input_offset += *transferred;
    return 0;
}

static int fake_write(void* opaque, const std::uint8_t* data, std::uint32_t size,
                      std::uint16_t timeout, std::uint32_t* transferred) {
    auto& fake = *static_cast<FakeUsb*>(opaque);
    fake.last_timeout = timeout;
    if (fake.write_error) return fake.write_error;
    if (fake.overreport_write) {
        *transferred = size + 1;
        return 0;
    }
    *transferred = size < fake.max_chunk ? size : fake.max_chunk;
    for (std::size_t i = 0; i < *transferred; ++i)
        fake.output[fake.output_size + i] = data[i];
    fake.output_size += *transferred;
    return 0;
}

int main() {
    FakeUsb fake;
    for (std::size_t i = 0; i < fake.input.size(); ++i)
        fake.input[i] = static_cast<std::uint8_t>(i + 1);

    MtpUsbFsTransportContext context({&fake, fake_read, fake_write}, 1234);
    MtpTransportIO io(context.transport());

    std::array<std::uint8_t, 8> input{};
    assert(io.read_all(input.data(), input.size()).ok());
    for (std::size_t i = 0; i < input.size(); ++i)
        assert(input[i] == i + 1);
    assert(fake.last_timeout == 1234);

    const std::array<std::uint8_t, 7> output{{9,8,7,6,5,4,3}};
    assert(io.write_all(output.data(), output.size()).ok());
    assert(fake.output_size == output.size());
    for (std::size_t i = 0; i < output.size(); ++i)
        assert(fake.output[i] == output[i]);

    fake.read_error = ETIMEDOUT;
    std::uint8_t byte = 0;
    std::size_t transferred = 0;
    const Status timeout = context.transport().bulk_read(
        context.transport().context, &byte, 1, transferred);
    assert(!timeout.ok() && timeout.code == ErrorCode::Timeout);

    fake.read_error = ENODEV;
    const Status disconnected = context.transport().bulk_read(
        context.transport().context, &byte, 1, transferred);
    assert(!disconnected.ok() && disconnected.code == ErrorCode::NotConnected);

    // EINVAL from the kernel USB completion ioctl can describe a stale
    // endpoint completion, not invalid caller arguments.
    fake.read_error = EINVAL;
    transferred = 99;
    const Status stale_completion = context.transport().bulk_read(
        context.transport().context, &byte, 1, transferred);
    assert(!stale_completion.ok() &&
           stale_completion.code == ErrorCode::IoError);
    assert(transferred == 0);

    fake.read_error = 0;
    fake.max_chunk = 0;
    const Status no_progress = io.read_all(&byte, 1);
    assert(!no_progress.ok() && no_progress.code == ErrorCode::IoError);

    // A platform callback must never be allowed to claim more bytes than
    // the caller's buffer can hold.
    fake.max_chunk = 3;
    fake.overreport_read = true;
    transferred = 99;
    const Status oversized_read = context.transport().bulk_read(
        context.transport().context, &byte, 1, transferred);
    assert(!oversized_read.ok() && oversized_read.code == ErrorCode::IoError);
    assert(transferred == 0);

    fake.overreport_read = false;
    fake.overreport_write = true;
    transferred = 99;
    const Status oversized_write = context.transport().bulk_write(
        context.transport().context, &byte, 1, transferred);
    assert(!oversized_write.ok() && oversized_write.code == ErrorCode::IoError);
    assert(transferred == 0);

    MtpUsbFsTransportContext missing({});
    const Status absent = missing.transport().bulk_read(
        missing.transport().context, &byte, 1, transferred);
    assert(!absent.ok() && absent.code == ErrorCode::NotConnected);
    return 0;
}
