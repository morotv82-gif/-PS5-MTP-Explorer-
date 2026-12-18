# PS5 SDK feasibility findings

Reviewed PS5Dev/PS5SDK at commit `a2e03a2a0231a3a3397fa6cd087a01ca6d04f273`.

## Verified by CI

The isolated `ps5_sdk_posix_probe` target compiles and links with the pinned SDK toolchain and CRT. The resulting artifact is an ELF64 x86-64 FreeBSD-targeted static PIE. The probe checks feature visibility for `O_NOFOLLOW` and `O_DIRECTORY`, visibility of the POSIX `openat` declaration, and link resolution for the selected imports.

Latest workflow run: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50198526002

The corresponding host build and test suite also passed: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50198525847

The latest probe artifact is named `ps5-sdk-posix-probe-elf` (59,700 bytes; SHA-256 digest reported by GitHub Actions: `b1983e190a16433aee3e2195645344f6ef5695194ba254c7f65e66056f7e7a1e`).

This is a compile/link result only. The ELF has not been executed on a PS5, and the probe does not verify runtime behavior or the ABI of imported functions.

## POSIX import caveats

At the reviewed SDK revision, `ps5/libkernel.h` declares `_openat` through the SDK's generic import macro as a `uint64_t(void)` declaration. The latest probe avoids a function-pointer reinterpret cast and instead declares a private C-linkage symbol alias named `ps5_openat_import` with assembler symbol name `_openat` and the expected POSIX-shaped variadic signature. This proves that the linker resolves the symbol under that name; it does not prove that the runtime implementation has the expected argument handling, return semantics, or ABI.

The SDK CRT source declares wrappers for `close(int)` and `dup(int)`, and its resolver list includes `close`, `dup`, and the underscored `_openat` import. This is useful source-level evidence, but still not a target runtime test.

The production `src/core/posix_rooted_fs.cpp` continues to call the standard `::openat`, `::dup`, and `::close` interfaces. It has not yet been adapted or built as part of the PS5 SDK target. Do not change it until the SDK's wrapper mapping and runtime ABI are established.

## C++ and USB limitations

The SDK README says that the C++ standard library (STL) is not supported and that the SDK cannot currently build full proper applications. Its toolchain also explicitly adds `-nostdinc++`, so the project's STL-dependent C++ core cannot be assumed buildable with this toolchain. The current CI target intentionally builds only a small standalone probe, not the full C++ core.

The SDK tree contains FreeBSD-derived USB headers, including `libusb.h` and `dev/usb/usb_ioctl.h`, but the reviewed tree contains no libusb binary library (`.a` or `.so`). Header presence alone does not prove that libusb is implemented, that USB device nodes are exposed to payloads, or that the PS5 runtime permits userland access to USB devices.

## Next validation gates

1. Continue source-level investigation of the SDK CRT/import model and design a narrow PS5 POSIX compatibility layer only after the symbol mapping and ABI are supported by evidence.
2. Determine whether a supported C++ standard library/runtime exists for the intended PS5 payload environment. If not, evaluate a deliberately scoped alternative rather than attempting to compile the current STL-dependent core unchanged.
3. On an actual target, verify available USB device nodes, permissions, enumeration, descriptor reads, interface claiming, and bulk transfers before implementing the MTP USB adapter.
4. Keep PS4 USB APIs out of the PS5 backend unless PS5 symbols and ABI are independently verified.

No production USB backend, full PS5 application, or successful PS5 runtime execution is claimed by these findings.
