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

- GitHub Actions run #931 (run ID `50426578717`, commit `3f9639e96bdf2b3fbb84d86375ddcc0cb45f1839`) passed configure, build, all 22 normal CTest targets, a separate AddressSanitizer + UndefinedBehaviorSanitizer build, and all 22 sanitizer CTest targets. Total: 44 successful test executions. The new USB descriptor parser tests include valid MTP endpoint selection, alternate-setting fallback, missing bulk endpoints, truncated configuration lengths, null input, and malformed descriptor lengths.

- GitHub Actions run #914 (run ID `50425486046`) passed configure, build, and all 21 CTest targets after the 4,096-entry directory-limit regression test was added and its fake transport type was corrected.
- GitHub Actions run #915 (run ID `50425577633`) passed configure, build, all 21 normal CTest targets, a separate AddressSanitizer + UndefinedBehaviorSanitizer build, and all 21 sanitizer CTest targets. Total: 42 successful test executions across normal and sanitizer configurations.
- GitHub Actions run #936 (run ID `50426735589`, commit `99983988871c51821a45a23adf9cf6cebce95572`) passed the updated 22-target suite in both normal and ASan/UBSan builds after adding endpoint-count consistency and descriptor-order checks.
- GitHub Actions PS5 SDK compile probe run #6 (run ID `50427336668`, commit `5f359a7919f52d681413b0c2769222cc140c6a2d`) succeeded with the official PS5 Payload SDK v0.50 toolchain. All 22 provider-neutral core translation units compiled for `x86_64-sie-ps5`, the `ps5_sdk_posix_probe` compiled and linked successfully (including references to `openat`, `dup`, and `close`), and `libmtp_explorer_core.a` was created. This confirms compile/link compatibility for the current core and the tested POSIX declarations only; it does not create the application ELF/payload or prove runtime behavior on a console.
- GitHub Actions host run #945 (run ID `50427336629`, commit `5f359a7919f52d681413b0c2769222cc140c6a2d`) passed the host test workflow.
- GitHub Actions PS5 SDK compile probe run #7 (run ID `50427423734`, commit `fd1e5cb2168dfe8813d1b6ce7b4d5bff7567750f`) repeated the successful PS5 core compile and POSIX probe link after the research update.
- GitHub Actions host run #946 (run ID `50427423748`, commit `fd1e5cb2168dfe8813d1b6ce7b4d5bff7567750f`) passed the host test workflow.
- GitHub Actions PS5 SDK compile probe run #24 (run ID `50427638490`, commit `7e4a80eeed9b7e1e0725b09cdcf2d67ae7da66a3`) passed the expanded build: core library, POSIX probe, USB ioctl header probe, diagnostic payload ELF, and the vendored FreeBSD 11.4 `libusb20` UGEN static library all compiled/linked. The diagnostic artifact was verified as ELF64 PIE for x86-64 and uploaded as [ps5-mtp-explorer-diagnostic-elf](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50427638490/artifacts/17283654541). The payload currently only sends a startup notification; it does not initialize USB or MTP. The libusb20 archive is built separately and is not yet wired to the MTP transport.
- These are compile/link and Linux host results. They do not verify USB enumeration, USB bulk transfers, PS5 filesystem access, controller input, or execution on a console.
- GitHub Actions PS5 SDK build run #14 (run ID `50427529025`, commit `4a82d56978eba6a87a81fc0407a0efd09d87cce3`) succeeded with PS5 Payload SDK v0.50. It compiled all 22 core translation units for `x86_64-sie-ps5`, linked the POSIX probe (`openat`, `dup`, `close`), linked the opt-in diagnostic entry point against `libmtp_explorer_core.a`, and uploaded `ps5_mtp_explorer.elf` as artifact `ps5-mtp-explorer-diagnostic-elf` (artifact ID `17284810309`). This is a real SDK-built ELF with a minimal startup notification; it is **not** an MTP-capable file manager and has not been run on a console.

Still pending:
- Implement and verify a concrete PS5 USB Host adapter. `docs/usb-mtp-research.md` records candidate FreeBSD/libusb-style headers but no proven linked runtime implementation or usable device-node path.
- The inspected PS5SDK `include/sys/fcntl.h` declares `openat` when BSD or POSIX.1-2008 visibility is enabled, while `O_NOFOLLOW` and `O_DIRECTORY` are guarded by `__BSD_VISIBLE`. The opt-in `ps5_sdk_posix_probe` target (`-DMTP_EXPLORER_BUILD_PS5_POSIX_PROBE=ON`) now passes compile/link with the actual PS5 SDK toolchain. Runtime behavior still requires target verification.
- An opt-in `ps5_sdk_usb_ioctl_probe` now compiles declarations and ioctl constants from the SDK's FreeBSD USB headers. Its target build result is pending; even a successful compile will not prove that matching device nodes/ioctls exist or are accessible in the PS5 runtime.
- The optional POSIX probe has passed with the PS5 SDK toolchain: the SDK exposes `O_NOFOLLOW`, `O_DIRECTORY`, and linkable `openat`, `dup`, and `close` symbols. This establishes compile/link compatibility only; it does not prove runtime path behavior or permissions on PS5.
- Implement the concrete PS5 `FileSystemProvider` with trusted root acquisition, storage-specific permission checks, safe temporary-file creation, commit-time collision checks, and atomic publication where supported. The POSIX rooted helper is only a host reference implementation and does not provide the complete provider.
- Verify internal/external storage visibility and write permissions on the actual console.
- A minimal diagnostic payload entry point now exists and links successfully; it only sends a startup notification. The real MTP application lifecycle, initialization/shutdown, and error reporting are still pending.
- Implement the controller UI, transfer queue screen, and controller input mapping.
- A reproducible PS5 SDK build pipeline now emits a diagnostic ELF artifact. The production MTP payload, USB/filesystem integration, UI, and runtime packaging are still pending.
- Compile with the actual PS5 toolchain, then verify USB enumeration, MTP session, directory listing, bidirectional transfer, cancellation/disconnect recovery, and internal/external storage permissions on-console.

The project is **not yet ready for final console validation**: USB and filesystem platform adapters, UI/entry point, PS5 build integration, and the ELF artifact are still absent. Do not mark these complete based on host CI.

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
