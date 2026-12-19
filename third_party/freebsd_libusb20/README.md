# Vendored FreeBSD libusb20 (UGEN 2.0)

The source files in this directory are copied from the FreeBSD `releng/11.4` branch:

- `libusb20.c`
- `libusb20_desc.c`
- `libusb20_ugen20.c`
- `libusb20_int.h`

Upstream source directory: https://github.com/freebsd/freebsd-src/tree/releng/11.4/lib/libusb

These files retain their upstream BSD 2-Clause license notices. The public headers
(`libusb20.h`, `libusb20_desc.h`, and the FreeBSD USB headers) are supplied by
the PS5 Payload SDK sysroot; they are not duplicated here.

This is an optional build target enabled with
`-DMTP_EXPLORER_BUILD_PS5_LIBUSB20=ON`. Successful compilation only proves
that this FreeBSD 11.4 userland implementation can be built against the SDK's
headers and libraries. It does **not** prove that the PS5 runtime exposes
`/dev/usbctl`, `/dev/usb`, or `/dev/ugen*`, that a payload has permission to
open them, or that the kernel implements the expected UGEN ioctl ABI. Those
questions require a separate, read-only runtime probe on the console.
