# USB / MTP research notes

## Confirmed from the inspected PS5 Payload SDK source

- The PS5 Payload SDK describes itself as an SDK for payloads targeting exploited PS5 systems.
- Its README documents a POSIX-oriented build flow using Clang/LLD and Make, with CMake listed among optional tools.
- The SDK Makefiles target `x86_64-sie-ps5`; this is the relevant payload target shown by the inspected build files.
- The inspected `include/ps5/kernel.h` declares kernel helper functions and an address symbol named `KERNEL_ADDRESS_BUS_DATA_DEVICES`.

## Host-side USB descriptor parser now implemented

The portable core now includes `mtp_usb_descriptor.hpp/.cpp`, which parses a USB configuration descriptor and selects a Still Image/MTP interface with bulk IN and OUT endpoints. It records the interface number, alternate setting, endpoint addresses, maximum packet sizes, and an optional interrupt-IN endpoint. Tests cover malformed/truncated descriptors, alternate-setting selection, declared-versus-actual endpoint counts, and endpoint descriptors appearing before an interface. This is a pure descriptor parser: it does not enumerate devices, open a USB interface, claim endpoints, or transfer USB packets.

## Important new finding: FreeBSD USB userland headers are present

A recursive inspection of the current `ps5-payload-dev/sdk` source tree found a substantial set of FreeBSD USB headers, including:

- `include/freebsd/libusb.h`
- `include/freebsd/libusb20.h`
- `include/freebsd/dev/usb/usb_ioctl.h`
- `include/freebsd/dev/usb/usbdi.h`
- `include/freebsd/dev/usb/usb_transfer.h`

The inspected declarations are significant:
- `libusb.h` defines USB device, interface, endpoint, transfer-type, bulk-transfer and control-transfer abstractions.
- `libusb20.h` declares the FreeBSD libusb20 interface and explicitly defines `LIBUSB20_MODE_HOST` and `LIBUSB20_MODE_DEVICE`.
- `usb_ioctl.h` contains userland USB device information structures and endpoint transfer ioctl structures.
- `usb_ioctl.h` also lists `USB_TEMP_MTP`, but this is a USB template enumeration and does not establish that a PS5 process can use the phone's MTP responder as a client.

This changes the research status: there is a plausible FreeBSD/libusb-style API surface worth investigating, rather than only a missing Sony-specific API. A further inspection of the SDK build files found that its top-level build includes `crt`, `sce_stubs`, `libc`, `libufs`, `include`, and `host`; it does not show a libusb/libusb20 implementation target. The SDK's `sce_stubs/Makefile` generates SCE link stubs from firmware SPRX symbol data; those stubs are not implementations of USB functionality. The inspected tree also did not reveal a `libusb` source implementation. Therefore **the headers are declarations, not proof of a usable runtime**. The current inspection has not established that a matching libusb/libusb20 implementation is linked into the payload, that its device backend can open PS5 USB devices, that the required device nodes/ioctls exist and are accessible to a homebrew process, or that the USB host controller is exposed through this path.

## etaHEN source-tree observation

The inspected etaHEN source tree contains files named `libSceUsbd.so`, `libSceUsbStorage.so`, and `libSceUsbStorageDialog.so`. Their presence alone does not prove callable USB-host APIs. Treat them as library artifacts until their actual exported symbols, linkage status, and runtime semantics are verified. SDL's `SDL_hidapi.h` header is also present, but HID support is not equivalent to general USB/MTP support.

## Not established

- A working PS5 USB host-controller path callable by a homebrew payload.
- A linked and functional libusb/libusb20 implementation for this target.
- Accessible USB device nodes and required permissions.
- Device enumeration and descriptor reads from a PS5 process.
- MTP session setup, object enumeration, or file transfers.
- Which PS5 storage paths are safe and supported for this application.

The inspected `include/ps5/kernel.h` does not itself declare a public USB host-controller or MTP API. A code search for `sceUsbd` in the inspected SDK and etaHEN repositories did not return matching source declarations. This is not proof that no lower-level route exists.

## Required proof-of-concept milestones

1. Confirm the SDK's FreeBSD/libusb headers are compatible with the selected compiler and target ABI.
2. Locate the matching libusb/libusb20 implementation and determine whether it is available to a payload.
3. Verify the USB device-node and ioctl path on the target environment without modifying kernel security flags.
4. Enumerate a connected USB device and read its descriptors.
5. Identify the Android MTP interface and bulk endpoints.
6. Establish an MTP session and request device/storage information.
7. List one directory and read one small test object.
8. Test disconnects and timeouts without crashing or corrupting storage.

## Android MTP protocol boundary

The Android phone is expected to act as the MTP responder. The PS5 application must provide the host-side transport and MTP initiator. These are separate layers: USB enumeration is not the same as MTP session support.

## Safety constraints

- Do not modify kernel security flags or credentials to make USB work.
- Do not write to undocumented internal PS5 paths.
- Keep initial storage tests non-destructive and use disposable test files.
- Mark hardware support as unverified until tested on the target console.

## FreeBSD UGEN backend source inspection (19 Dec 2026)

The upstream FreeBSD userland implementation was inspected to identify what the SDK headers would actually require. The FreeBSD `lib/libusb/Makefile` builds the libusb20 core from `libusb20.c`, `libusb20_desc.c`, and `libusb20_ugen20.c`; the SDK's installed headers alone do not supply these object files or a prebuilt target library.

The UGEN backend source opens `/dev/usbctl` and `/dev/usb`, then opens per-device nodes under that directory (with a fallback to `/dev/ugen<bus>.<address>`). It performs USB operations through FreeBSD USB ioctls such as device descriptor, device-info, and transfer ioctls. This gives us a concrete candidate path to verify, but **does not prove these device nodes, ioctl numbers/structures, permissions, or UGEN backend behavior exist in the PS5 runtime**.

Primary upstream references:
- [FreeBSD libusb Makefile](https://github.com/freebsd/freebsd-src/blob/main/lib/libusb/Makefile)
- [FreeBSD libusb20 UGEN backend](https://github.com/freebsd/freebsd-src/blob/main/lib/libusb/libusb20_ugen20.c)
- [FreeBSD libusb20 core](https://github.com/freebsd/freebsd-src/blob/main/lib/libusb/libusb20.c)

Compatibility warning: these references are current FreeBSD source, while the PS5 Payload SDK toolchain declares a FreeBSD 9 target and the PS5 kernel is modified. We must compare the exact ioctl ABI and structure layouts shipped in the PS5 SDK against the backend source before compiling or using it. A FreeBSD userland library must not be copied or linked blindly.

Next USB proof steps:
1. Verify whether the PS5 runtime exposes `/dev/usbctl`, `/dev/usb`, or `/dev/ugen*` to the payload without privilege escalation.
2. Compare the SDK's USB ioctl definitions and structures with the selected FreeBSD backend revision.
3. Build the smallest read-only enumeration probe; do not claim interfaces or issue bulk writes yet.
4. Only after enumeration succeeds, test interface claim/alternate-setting and bulk IN/OUT with a disposable device and explicit timeout handling.

## Vendored FreeBSD 11.4 libusb20 compile milestone

The project now vendors the FreeBSD `releng/11.4` libusb20 userland implementation (`libusb20.c`, `libusb20_desc.c`, `libusb20_ugen20.c`, and its private header) under the source files' retained BSD-2-Clause notices. This revision matches the FreeBSD 11.4-era USB ioctl header shipped in the inspected PS5 Payload SDK more closely than current FreeBSD main.

The optional CMake target `MTP_EXPLORER_BUILD_PS5_LIBUSB20=ON` builds a separate static archive, `libps5_libusb20.a`. GitHub Actions PS5 SDK run #24 (19 Dec 2026) successfully compiled all three C sources and created that archive, while also producing the separate diagnostic ELF and passing the POSIX and USB ioctl header probes.

This is a meaningful compile milestone, **not yet a concrete MTP transport**:
- The archive is not yet linked into the diagnostic payload or connected to `MtpTransport`.
- The FreeBSD UGEN backend expects `/dev/usbctl`, `/dev/usb`, and `/dev/ugen<bus>.<address>` device nodes and FreeBSD USB ioctl behavior.
- No evidence yet shows that those nodes exist on the PS5, are accessible to a payload, or expose a compatible host-mode controller.
- No USB device enumeration, interface claim, bulk transfer, or MTP session has been tested on console.

The next engineering step is to write a narrowly scoped, read-only PS5 runtime probe that checks the candidate device nodes and attempts backend enumeration without issuing configuration changes, interface claims, resets, or writes. Only if the runtime proves the UGEN path exists should we connect the library to the MTP transport and proceed to interface/endpoint tests.
