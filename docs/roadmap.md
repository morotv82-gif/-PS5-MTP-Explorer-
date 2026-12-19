# PS5 MTP Explorer

A PS5 homebrew file manager and bidirectional file-transfer project for browsing an Android phone over USB MTP.

## Product target

**The target is a PS5 homebrew ELF/payload**, not a desktop program, Android app, or PS4 port. The initial runtime target is a compatible PS5 payload loader in the user's jailbroken PS5 environment. A host build exists only for unit tests.

For development, the Android phone-to-PS5 USB Host connection is treated as available. The MTP protocol is being implemented against a bulk-transfer callback interface; the final callback adapter must be connected to the PS5 runtime's actual USB API.

## Planned features

- Browse Android MTP storage and directories.
- Transfer files in both directions: Android → PS5 and PS5 → Android.
- Copy to supported PS5 internal or external storage paths.
- Show transfer progress, speed, cancellation, and clear errors.
- Stream large files rather than loading complete files into memory.
- Controller-friendly PS5 file-manager interface.
- Archive support may be considered after reliable file transfers.

## Current implementation

- Provider-neutral file and transfer models.
- Storage-root validation before exposing provider results to the browser: bounded root count, unique opaque IDs, nonempty safe display labels, and valid root kinds.
- FIFO transfer queue model with stable numeric IDs, one active transfer, progress validation, completion/failure/cancellation, and pending-count tracking.
- Transfer-rate meter that reports average bytes/second and ETA from caller-supplied monotonic timestamps, with validation for backwards samples and overflow-safe calculations.
- Controller-facing transfer queue view model for selection, FIFO start, and cancellation of pending or active transfers.
- Transfer coordinator connects queue progress with average speed and ETA snapshots for the active job; platform I/O remains separate.
- MTP container-header encode/decode with bounded length validation.
- Callback-based bulk transport contract.
- Bounded USB configuration-descriptor parser that identifies Still Image/MTP interfaces and their bulk IN/OUT endpoints, including alternate-setting fallback, endpoint-count consistency checks, descriptor-order validation, and optional interrupt-IN endpoint capture; this parses descriptors only and does not enumerate USB devices or perform I/O.
- MTP OpenSession / CloseSession transaction handling.
- MTP data-in phase for GetDeviceInfo, including Data-container and Response-container validation.
- Bounded DeviceInfo dataset parser with UTF-16LE validation and UTF-8 conversion.
- GetStorageIDs data request and bounded storage-ID dataset parser.
- GetStorageInfo data request and bounded StorageInfo parser, including UTF-16LE description and volume strings.
- GetObjectHandles request (storage ID, format, association) and bounded object-handle list parser.
- GetObjectInfo request and bounded metadata parser for filenames, dates, sizes, formats, dimensions, and parent handles.
- Transactional directory listing: GetObjectHandles followed by GetObjectInfo for each entry, mapped to provider-neutral file entries; enumeration is capped at 4,096 entries and returns `ResourceLimit` rather than issuing an unbounded sequence of follow-up requests.
- Fake-transport tests covering partial reads/writes, data phase, malformed operation codes, and a 35,000-byte streamed upload.
- MTP ObjectInfo upload dataset builder with strict UTF-8 validation and UTF-16LE encoding.
- High-level upload orchestration validates the SendObjectInfo response tuple before streaming SendObject.
- Generic file streaming with bounded buffers, partial I/O, cancellation, progress, exact-size checks, and temporary-write/commit/abort semantics.
- Safe file-copy planning with writable-root checks, regular/readable/known-size source validation, path validation, and explicit skip/rename/replace conflict policies; rename preserves filename extensions and never silently overwrites.
- Provider-to-provider file-copy service opens a source reader and destination atomic writer, then streams through the bounded copy engine with cancellation and progress callbacks; rejects a same-provider same-root self-copy.
- Explicit conflict planning is checked against the current destination listing; the platform atomic writer must re-check collisions at commit time to close time-of-check/time-of-use races.
- MTP-to-filesystem and filesystem-to-MTP bridge functions, plus a provider-neutral PS5 storage-root/filesystem adapter contract.
- Path validation and bridge tests for streamed download, size mismatch, and traversal rejection.
- POSIX rooted-file opening through a trusted directory file descriptor: descriptor-relative `openat` traversal applies `O_NOFOLLOW` to every path component, with host tests rejecting parent traversal and intermediate/final symlink escapes. This is a host-side POSIX reference implementation; PS5 SDK compatibility is not yet established.
- File-to-MTP upload bridge tests for partial source reads, progress, cancellation, metadata-response mismatch, source failure, and zero-byte files.
- Provider-neutral file-browser state for root selection, directory navigation, refresh, stable selection, and controller-style movement.
- Architecture and roadmap explicitly target PS5 homebrew.

## Verification status (19 Dec 2026)

### Host tests

- GitHub Actions host run #963 (run ID `50427638447`, commit `7e4a80eeed9b7e1e0725b09cdcf2d67ae7da66a3`) passed configure, build, all 22 normal CTest targets, a separate AddressSanitizer + UndefinedBehaviorSanitizer build, and all 22 sanitizer CTest targets: 44 successful test executions.
- Earlier runs #915 and #936 also passed their then-current 21- and 22-target normal/sanitizer suites.

### PS5 SDK compile and ELF

- GitHub Actions PS5 SDK run #24 (run ID `50427638490`, commit `7e4a80eeed9b7e1e0725b09cdcf2d67ae7da66a3`) passed with the official PS5 Payload SDK v0.50 toolchain.
- All 22 provider-neutral core translation units compiled for `x86_64-sie-ps5`.
- The POSIX probe compiled and linked references to `openat`, `dup`, and `close`, with `O_NOFOLLOW` and `O_DIRECTORY` visible.
- The USB ioctl probe compiled against the SDK's FreeBSD USB declarations, including `usb_device_info`, `usb_fs_endpoint`, `usb_fs_init`, and the UGEN ioctl constants.
- The vendored FreeBSD 11.4 `libusb20` UGEN implementation compiled into `libps5_libusb20.a`.
- The diagnostic payload linked both `libmtp_explorer_core.a` and `libps5_libusb20.a`; the workflow verified the output as an x86-64 ELF and uploaded the artifact.
- GitHub Actions PS5 SDK run #30 (run ID `50427786515`, commit `ae94c4f9f0f64641d2f4aa53e6590177868178a5`) passed after linking the UGEN backend into the diagnostic ELF. It uploaded [the diagnostic ELF artifact](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50427786515/artifacts/17284088285).
- GitHub Actions PS5 SDK run #33 (run ID `50427837253`, commit `e576b96e7ba7aed7115d35480c0dd9a440a43744`) passed with the read-only UGEN enumeration and MTP configuration-descriptor scan included. It uploaded [the newer diagnostic ELF artifact](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50427837253/artifacts/17285010143).
- The PS5-specific `Ps5UgenMtpTransport` adapter is now implemented and compiled into the payload. It selects a host-mode Still Image/MTP interface, validates bulk IN/OUT endpoints, opens the selected alternate setting, and provides bounded synchronous bulk callbacks with 10-second timeouts and disconnect/error mapping. It does not automatically detach a kernel driver.
- GitHub Actions PS5 SDK run #48 (run ID `50428101734`, commit `f96d7585a734f5b436842075c61d10514d8ddab5`) and run #49 (run ID `50428109647`, commit `f750532ef1969f34ae4aa71353ed76a37f199eba`) passed after the adapter was linked into the diagnostic ELF. The latest artifact is [available here](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50428109647/artifacts/17285270746). The ELF was verified as ELF64 PIE for x86-64.
- The diagnostic payload currently instantiates the adapter to ensure it is linked, but it does **not** call `open_first_mtp_device()`; it performs only the read-only node/enumeration/configuration-descriptor scan. No USB interface has been claimed and no bulk transfer has been attempted.
- The current diagnostic checks `/dev/usbctl` and `/dev/usb`, asks the UGEN backend to enumerate devices, reads configuration descriptors, and counts MTP Still Image interfaces with both bulk IN and bulk OUT endpoints. It does not claim/detach interfaces, alter configurations, reset devices, submit bulk transfers, or open an MTP session.

These results establish compiler, header, and link compatibility for the tested source. They do **not** establish that the PS5 runtime exposes `/dev/usbctl`, `/dev/usb`, or `/dev/ugen*`, that the payload can access those nodes, that the runtime UGEN ioctl ABI matches the vendored FreeBSD backend, or that USB transfers work on-console. The diagnostic payload has not yet been run on a PS5.

### Remaining work

1. Run the existing read-only UGEN/descriptor diagnostic on the actual PS5 and record device-node access, enumerated devices, and MTP bulk-endpoint candidates.
2. If enumeration works, implement a narrow PS5 USB Host adapter around the compiled UGEN backend, with explicit device selection, interface/alternate-setting handling, bulk IN/OUT, bounded timeouts, and disconnect/error mapping.
3. Connect the adapter to the existing `MtpTransport` and test Android MTP DeviceInfo, StorageIDs, and directory listing.
4. Implement the concrete PS5 `FileSystemProvider`: trusted storage-root acquisition, permissions, safe temporary-file creation, commit-time collision checks, and atomic publication where supported.
5. Add the real MTP payload lifecycle, controller UI, transfer queue screen, and controller input.
6. Test bidirectional transfer, cancellation, disconnect recovery, and internal/external storage permissions on-console.

The project is **not yet ready for user file transfers or final console validation**. The current ELF is diagnostic, and the UGEN backend has only passed compile/link checks. Do not treat these milestones as proof of runtime USB support.

## PS5 SDK/runtime note

The PS5 Payload SDK documents payload/ELF workflows and notes limitations around full standalone application support. Accordingly, the first deliverable is planned as a PS5 payload/homebrew prototype, not an assumed native PS5 application package. See the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) and [PS5 SDK project](https://github.com/PS5Dev/PS5SDK).

## Repository layout

- `include/mtp_explorer/` — provider-neutral models and MTP interfaces.
- `src/core/` — portable protocol and transfer logic.
- `tests/` — host-side unit tests.
- `docs/architecture.md` — PS5 homebrew architecture.
- `docs/ps4-portability-review.md` — documentation only: what can and cannot be reused from PS4 MTP Explorer.
- `docs/ps4-mtp-protocol-analysis.md` — documentation only: protocol and transfer analysis of the PS4 reference project.

The `ps4`-named files are research documents under `docs/`; there is currently no PS4-specific executable, USB adapter, or PS4 source directory in this repository.
- `docs/roadmap.md` — staged PS5 implementation plan.

## Host-side tests

Requires CMake 3.16+ and a C++17 compiler:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Host tests do not prove PS5 compatibility. PS5 SDK compilation and on-console execution are separate milestones.

## Development principles

1. Keep PS5-specific USB and filesystem code behind interfaces.
2. Do not reuse PS4 executables, module IDs, or USB ABI by assumption.
3. Validate all MTP lengths and transaction IDs.
4. Never silently overwrite destination files.
5. Do not claim a feature is complete until tested on the PS5 target.
6. No PKG installation or system-security modification is in the initial scope.

## License

No project license has been selected yet. All rights reserved by default until a license is added.
