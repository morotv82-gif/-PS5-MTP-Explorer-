# PS5 USB FS host-side validation

## Purpose

The host test target compiles the production `platform/ps5/ps5_usb_fs_bulk.cpp`
against a narrow mock of the USB FS ioctl ABI. Its purpose is to exercise the
adapter's userspace sequencing, bounds checks, completion handling, and cleanup
without requiring a PS5.

The mock header is intentionally limited to the declarations used by this
translation unit. Its structure layouts and ioctl values are based on the
pinned PS5Dev SDK header
[`PS5Dev/PS5SDK/include/dev/usb/usb_ioctl.h`](https://github.com/PS5Dev/PS5SDK/blob/a2e03a2a0231a3a3397fa6cd087a01ca6d04f273/include/dev/usb/usb_ioctl.h)
at commit `a2e03a2a0231a3a3397fa6cd087a01ca6d04f273`. The production payload
continues to include the real SDK header; the mock is only placed first on the
include path for the host test target.

## Covered cases

- Initialize a two-endpoint USB FS pipe pair.
- Open Bulk IN and Bulk OUT endpoints and consume the negotiated
  `max_bufsize` and `max_packet_length` returned by `USB_FS_OPEN`.
- Reject zero, oversized, or non-packet-aligned negotiated buffer limits.
- Complete a short Bulk IN transfer and report the actual byte count.
- Submit a Bulk OUT transfer and verify the submitted bytes.
- Clean up the first endpoint if opening the second endpoint fails.
- Handle a pending `USB_FS_COMPLETE` followed by a poll timeout, issue
  `USB_FS_STOP`, and poison the endpoint pair.
- Close opened pipes and uninitialize the USB FS interface.

## Important limits

A passing host mock does **not** prove any of the following:

- That PS5 exposes the expected `/dev/ugen*` nodes to this payload.
- That the payload has permission to open or claim the phone's interface.
- That the PS5 kernel implements the same ioctl behavior as the SDK header.
- That `poll()` readiness on the actual PS5 device node matches the mock.
- That a real Android phone exposes a compatible MTP interface.
- That USB transfers, MTP sessions, disconnect recovery, or sustained large
  transfers work on console hardware.

The mock is a regression test for userspace logic, not a USB kernel emulator.
A read-only diagnostic run on a physical PS5 is still required before claiming
hardware compatibility.
