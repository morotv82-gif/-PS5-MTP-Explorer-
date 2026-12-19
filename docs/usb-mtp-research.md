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

The inspected declarations provide a candidate userland API surface:
- `libusb.h` defines USB device, interface, endpoint, transfer-type, bulk-transfer and control-transfer abstractions.
- `libusb20.h` declares the FreeBSD libusb20 interface and explicitly defines `LIBUSB20_MODE_HOST` and `LIBUSB20_MODE_DEVICE`.
- `usb_ioctl.h` contains userland USB device information structures and endpoint transfer ioctl structures.
- `usb_ioctl.h` also lists `USB_TEMP_MTP`, but this is a USB template enumeration and does not establish that a PS5 process can use the phone's MTP responder as a client.

The SDK's top-level build does not build libusb/libusb20 itself; the `sce_stubs/Makefile` generates SCE link stubs, not USB implementations. The project now vendors the FreeBSD 11.4 libusb20 userland implementation and builds it against the SDK headers. This removes the missing-userland-library blocker at compile/link time, but **does not prove a usable PS5 runtime**. The required device nodes/ioctls, permissions, controller exposure, and UGEN ABI still need on-console verification.

## etaHEN source-tree observation

The inspected etaHEN source tree contains files named `libSceUsbd.so`, `libSceUsbStorage.so`, and `libSceUsbStorageDialog.so`. Their presence alone does not prove callable USB-host APIs. Treat them as library artifacts until their actual exported symbols, linkage status, and runtime semantics are verified. SDL's `SDL_hidapi.h` header is also present, but HID support is not equivalent to general USB/MTP support.

## Not established

- A working PS5 USB host-controller path callable by a homebrew payload.
- Runtime functionality of the vendored libusb20 UGEN backend on PS5.
- Accessible USB device nodes and required permissions on the target console.
- Successful device enumeration and descriptor reads from a PS5 process.
- Successful MTP session setup, object enumeration, or file transfers on-console.
- Which PS5 storage paths are safe and supported for this application.

The inspected `include/ps5/kernel.h` does not itself declare a public USB host-controller or MTP API. A code search for `sceUsbd` in the inspected SDK and etaHEN repositories did not return matching source declarations. This is not proof that no lower-level route exists.

## Required proof-of-concept milestones

1. Run the compiled read-only UGEN/descriptor diagnostic on the target console and verify the device-node/ioctl path without modifying kernel security flags.
2. Confirm that the MTP bulk endpoints can be opened without detaching a kernel driver.
3. Establish an MTP session and request DeviceInfo, StorageIDs, and StorageInfo.
4. List one directory and read one small test object.
5. Test disconnects and timeouts without crashing or corrupting storage.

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

Compatibility warning: these references are FreeBSD 11.4 userland source, while the PS5 Payload SDK toolchain declares a FreeBSD 9 target and the PS5 kernel is modified. The project has compiled the backend against the SDK's shipped headers, but that does not prove the runtime ioctl ABI or kernel behavior matches. A FreeBSD userland library must not be assumed to work until tested on the console.

Next USB proof steps:
1. Run the read-only enumeration and MTP metadata diagnostic on the actual PS5.
2. Record whether the expected device nodes are present and accessible, and whether UGEN enumeration returns the connected Android phone.
3. Confirm that both bulk endpoints open and that OpenSession, GetDeviceInfo, GetStorageIDs, and GetStorageInfo succeed.
4. Only after those checks pass, add bounded directory listing and disposable-file download/upload tests.

## Vendored FreeBSD 11.4 libusb20 compile milestone

The project now vendors the FreeBSD `releng/11.4` libusb20 userland implementation (`libusb20.c`, `libusb20_desc.c`, `libusb20_ugen20.c`, and its private header) under the source files' retained BSD-2-Clause notices. This revision matches the FreeBSD 11.4-era USB ioctl header shipped in the inspected PS5 Payload SDK more closely than current FreeBSD main.

The optional CMake target `MTP_EXPLORER_BUILD_PS5_LIBUSB20=ON` builds a separate static archive, `libps5_libusb20.a`. GitHub Actions PS5 SDK run #24 (19 Dec 2026) successfully compiled all three C sources and created that archive, while also producing the separate diagnostic ELF and passing the POSIX and USB ioctl header probes.

This is a meaningful compile milestone for a **candidate PS5 UGEN MTP transport**, but runtime functionality is still unverified:
- The archive is now linked into the diagnostic ELF, and `Ps5UgenMtpTransport` is compiled and linked against it.
- The adapter selects host-mode MTP interfaces, validates bulk IN/OUT endpoints, opens both endpoint transfers, and exposes blocking callbacks with timeouts and disconnect/error mapping. It does not automatically detach a kernel driver.
- The diagnostic ELF now checks `/dev/usbctl` and `/dev/usb`, enumerates devices and MTP descriptors, attempts to open the bulk endpoints, opens an MTP session, requests DeviceInfo/StorageIDs/StorageInfo, and requests a bounded root-directory listing through ObjectHandles and ObjectInfo.
- GitHub Actions PS5 SDK run #58 passed the SDK build and ELF verification after adding the root-listing metadata diagnostic. The artifact is linked from the roadmap.
- No on-console run has yet confirmed that the device nodes, ioctl ABI, endpoint open, MTP transactions, or directory listing work on the PS5.

The next step is to run the diagnostic ELF on the target PS5 with an Android phone in MTP/File Transfer mode. The diagnostic does not read or write file contents; only after its results are known should we add disposable-file download and upload tests.
