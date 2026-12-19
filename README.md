# PS5 MTP Explorer

A PS5 homebrew file manager and bidirectional file-transfer project for browsing an Android phone over USB MTP.

> **Status: engineering release candidate (hardware validation pending).** The complete GUI and diagnostic payloads compile and link with the pinned PS5 Payload SDK, but neither has yet been verified on a physical PS5. Do not treat CI success as proof of USB, video, controller, storage, or transfer runtime compatibility.

## Product target

The target is a PS5 homebrew ELF/payload, not a desktop program, Android app, or PS4 port. Host builds are used only for platform-independent tests.

## Implemented capabilities

- Provider-neutral storage, directory browsing, file operations, and transfer orchestration.
- MTP container framing, command/response handling, bounded dataset parsing, session management, storage/object enumeration, and streamed object transfers.
- USB descriptor matching for an Android MTP interface and its bulk IN/OUT endpoints; optional interrupt event endpoints are ignored.
- PS5 USB Host adapter using the pinned SDK USB FS ioctl declarations and bounded `/dev/ugen` discovery.
- SDL2/DualSense GUI for browsing Android MTP storage and discovered PS5 filesystem roots.
- Single-file and bounded recursive directory copy, including nested and empty folders, progress, speed, ETA, cancellation, and non-overwriting conflict names.
- Rooted POSIX filesystem operations with descriptor-relative traversal, symlink protections, temporary writes, and no-replace publication.
- Journal-backed recovery for interrupted phone uploads, with conservative handling of stale MTP object handles.
- A read-only diagnostic payload that reports USB identity, interface/endpoint information, MTP session status, storage roots, and a bounded sample of root entries.

## Latest verified CI (2026-12-19)

Host tests and PS5 SDK probes passed on commit `61793648f19950b18ab60ede5e10c89c707dae04`. The full Payload SDK build passed on `725e2476f3537eb4bc593cd51ef7bb742bbf2d82`, which contains the same production USB adapter code; later commits only expanded tests and documentation:

| Workflow | Result | Run |
|---|---:|---|
| Host tests | 40/40 passed, including the USB FS mock suite | [Run 50418364288](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50418364288) |
| PS5 SDK POSIX/MTP probes | Passed; six probe ELF artifacts uploaded | [Run 50418364256](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50418364256) |
| Full PS5 Payload SDK build | Passed; GUI and diagnostic ELF artifacts uploaded | [Run 50418187150](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50418187150) |

The host USB FS mock compiles the production bulk adapter against the pinned SDK ABI subset and covers negotiated endpoint limits, short reads, writes, partial-open cleanup, and timeout poisoning. It does not emulate the PS5 USB kernel or prove physical-device behavior; see [host validation scope](docs/ps5-usb-fs-host-validation.md).

The full build checks both payload files as ELF64, little-endian, x86-64, position-independent executable files, then uploads them:

- **Interactive GUI:** [ps5-mtp-explorer-gui artifact](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50418187150/artifacts/17280152515) — ZIP size 940,984 bytes. SHA-256: `17d0de953a5cb267d37dda16ff76938744628b6617839333ff6d4c11be53c718`.
- **Read-only diagnostic:** [ps5-mtp-diagnostic-payload artifact](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50418187150/artifacts/17280476453) — ZIP size 341,813 bytes. SHA-256: `2373c31a7298e40387fc45e1240e995cdbcf24235f45a35fffea541fc11b55aa`.

GitHub Actions artifacts are temporary and currently expire on **2027-03-19**. These are CI artifacts, not a permanent GitHub Release.

## What is not yet verified

The following require a physical PS5 and a supported homebrew payload loader:

- USB device-node discovery, interface claim/release, bulk endpoint I/O, and Android MTP session establishment.
- Actual Android storage enumeration and both transfer directions.
- USB disconnect/reconnect, timeouts, interrupted transfers, cancellation, and cleanup.
- Internal/external storage mount visibility, write permissions, free space, and temporary spool capacity.
- SDL video output, DualSense input mappings, rendering, and firmware/runtime compatibility.
- Journal durability and power-loss recovery on the console.

The diagnostic payload is read-only. It does not upload, download, delete, rename, or modify phone files. See [PS5 diagnostic instructions](docs/ps5-diagnostic.md) and [GUI guide](docs/ps5-gui.md).

## Build and test

Host tests require CMake 3.16+ and a C++17 compiler:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

PS5 payload builds use the pinned PS5 Payload SDK v0.50 and the pinned PS5 SDL fork; see [the full-build workflow](.github/workflows/ps5-payload-sdk-core.yml).

## Safety and scope

- No silent overwrite of existing destination files.
- No automatic deletion based only on a persisted MTP object handle.
- No blind USB configuration switching or active-driver detachment.
- No PS4 executable, PS4 module identifier, or PS4 USB ABI is assumed.
- No PKG installation/launch or system-security modification is in scope.

## License

No project license has been selected. All rights are reserved by default; do not assume permission to redistribute or reuse the source or binaries. A license decision is required before a public distribution release.
