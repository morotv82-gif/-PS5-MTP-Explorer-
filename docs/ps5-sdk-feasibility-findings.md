# PS5 SDK feasibility findings

Reviewed PS5Dev/PS5SDK at commit `a2e03a2a0231a3a3397fa6cd087a01ca6d04f273`.

## Verified by CI

The isolated `ps5_sdk_posix_probe` target compiles and links with the pinned SDK toolchain and CRT. The resulting artifact is an ELF64 x86-64 FreeBSD-targeted static PIE. The probe verifies feature visibility for `O_NOFOLLOW` and `O_DIRECTORY`, visibility of the POSIX `openat` declaration, and link resolution for the selected CRT imports.

Workflow run: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50197226233

This is a compile/link result only. The probe is not executed on a PS5, and it does not verify runtime behavior of the imported functions.

## POSIX import caveat

At the reviewed SDK revision, `ps5/libkernel.h` declares `_openat` through the SDK's generic import macro with a `uint64_t` return and `void` argument list. The probe casts the imported symbol to the POSIX-shaped function pointer expected by the application. That cast permits linking but does not independently prove the runtime ABI/signature. The production `posix_rooted_fs.cpp` still calls the standard `openat` name and has not yet been adapted or built against this SDK.

## C++ and USB limitations

The SDK README explicitly states that its C++ standard library (STL) is not supported. The current CI target intentionally builds only a small probe, not the full C++ core.

The SDK tree contains FreeBSD-derived USB headers, including `libusb.h` and `dev/usb/usb_ioctl.h`, but this reviewed tree contains no libusb binary library (`.a` or `.so`). Header presence alone does not prove that libusb is implemented, that USB device nodes are exposed to payloads, or that the PS5 runtime permits userland access to USB devices.

## Next validation gates

1. Inspect the SDK CRT/import model and design a narrow PS5 POSIX compatibility shim; do not treat the current function-pointer cast as runtime proof.
2. Build isolated C/C++ compatibility probes without claiming the full STL-based core can currently build.
3. On an actual target, verify available USB device nodes, permissions, enumeration, descriptor reads, interface claiming, and bulk transfers before implementing the MTP USB adapter.
4. Keep PS4 USB APIs out of the PS5 backend unless PS5 symbols and ABI are independently verified.

No production USB backend or full PS5 application is claimed by these findings.
