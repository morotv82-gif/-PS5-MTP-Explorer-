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

The latest host test suite passed **42/42 tests** on commit
`4b69fcedc1eb595df22ed063c2258dd257d70361`. This includes deterministic
fault injection for interrupted/partial writes, EINTR retry, file and directory
fsync failures, close and rename failures, plus 256 KiB MTP upload and download roundtrips
verified byte-for-byte. Existing coverage includes corrupt/torn journal records,
checksum and invalid-header rejection, FIFO/non-directory path rejection, and
fail-closed provider behavior. The PS5 SDK POSIX/MTP probe
workflow passed on commit `4b69fcedc1eb595df22ed063c2258dd257d70361` and
uploaded six probe ELF artifacts. The full GUI and diagnostic PS5 Payload SDK
build passed on commit `7c1bcceeb3d74c3a03ac97f47a4eaa78fd6cd22e`, which
includes the journal open-flag hardening.

| Workflow | Result | Run |
|---|---:|---|
| Host tests | 42/42 passed | [Run 50424623986](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50424623986) |
| PS5 SDK POSIX/MTP probes | Passed; six probe ELF artifacts uploaded | [Run 50424624188](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50424624188) |
| Full PS5 Payload SDK build | Passed; GUI and diagnostic ELF artifacts uploaded | [Run 50422984462](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422984462) |

The stateful MTP simulator exercises the production wire session, browser, and
filesystem provider. It verifies browse/download/upload, zero-byte files plus 256 KiB
byte-for-byte upload and streamed-download roundtrips,
short transport reads and writes, device-side upload rejection and cleanup,
disconnect/reconnect with stale-handle safety, process-restart recovery, and
fail-closed behavior when the durable recovery journal is corrupt or truncated.
In the corrupt-journal case, root enumeration fails before MTP storage
enumeration; upload creation and cleanup retry are rejected; no remote upload
or delete command is sent; and the corrupt file remains unchanged. Journal
unit tests also cover invalid record magic, checksum mismatch, FIFO journal
paths, invalid storage roots, and refusal to append over corrupt data. See
[MTP simulator coverage](docs/mtp-device-simulator.md).

The USB FS host mock compiles the production bulk adapter against the pinned
SDK ABI subset and covers negotiated endpoint limits, short reads, writes,
partial-open cleanup, and timeout poisoning. It does not emulate the PS5 USB
kernel or prove physical-device behavior; see
[USB host validation scope](docs/ps5-usb-fs-host-validation.md).

Full Payload build artifacts (run 50422984462):

- **Interactive GUI:** [ps5-mtp-explorer-gui artifact](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422984462/artifacts/17282720802).
- **Read-only diagnostic:** [ps5-mtp-diagnostic-payload artifact](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422984462/artifacts/17282576136).

The six PS5 SDK probe ELF artifacts are available from
[run 50422998804](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422998804):
[POSIX](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422998804/artifacts/17281224584),
[USB ioctl](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422998804/artifacts/17283000084),
[MTP response](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422998804/artifacts/17282800524),
[MTP dataset reader](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422998804/artifacts/17281633635),
[MTP command](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422998804/artifacts/17282551102),
and [MTP container](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50422998804/artifacts/17282900279).
GitHub Actions artifacts are temporary and currently expire on **2027-03-19**.
These are CI artifacts, not a permanent GitHub Release.

## What is not yet verified

The following require a physical PS5 and a supported homebrew payload loader:

- USB device-node discovery, interface claim/release, bulk endpoint I/O, and Android MTP session establishment.
- Actual Android storage enumeration and both transfer directions.
- Physical USB disconnect/reconnect, timeouts, interrupted transfers, cancellation,
  and cleanup on the console (the host simulator covers only the software recovery
  path, not real USB/kernel behavior).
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
