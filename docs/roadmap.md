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
- POSIX rooted-file opening through a trusted directory file descriptor: descriptor-relative `openat` traversal applies `O_NOFOLLOW` to every path component.
- `PosixFileSystemProvider` now implements registered trusted roots, sorted metadata-only directory listings, regular-file readers, and atomic destination writers. It rejects symlink traversal, hides private temporary files, validates destination identity at commit, uses exclusive `linkat` publication for new files, and uses revalidated atomic `renameat` replacement for approved existing files. Root paths are not hard-coded; the platform layer must register only verified PS5 paths.
- File-to-MTP upload bridge tests for partial source reads, progress, cancellation, metadata-response mismatch, source failure, and zero-byte files.
- Provider-neutral file-browser state for root selection, directory navigation, refresh, stable selection, and controller-style movement.
- Architecture and roadmap explicitly target PS5 homebrew.

## Verification status (19 Dec 2026)

### Host tests

- GitHub Actions host run #963 (run ID `50427638447`, commit `7e4a80eeed9b7e1e0725b09cdcf2d67ae7da66a3`) passed all 22 normal CTest targets and all 22 AddressSanitizer + UndefinedBehaviorSanitizer CTest targets: 44 successful test executions.
- Earlier runs #915 and #936 also passed their then-current normal and sanitizer suites.

### PS5 SDK build and diagnostic ELF

- GitHub Actions PS5 SDK run #24 (run ID `50427638490`) passed with the official PS5 Payload SDK v0.50 toolchain.
- All 22 provider-neutral core translation units compiled for `x86_64-sie-ps5`.
- The POSIX probe compiled and linked references to `openat`, `dup`, and `close`, with `O_NOFOLLOW` and `O_DIRECTORY` visible.
- The USB ioctl probe compiled against the SDK's FreeBSD USB declarations, including the UGEN ioctl structures and constants.
- The vendored FreeBSD 11.4 `libusb20` UGEN implementation compiled into `libps5_libusb20.a`.
- The PS5-specific `Ps5UgenMtpTransport` adapter compiled and linked. It enumerates host-mode devices, selects a Still Image/MTP interface with valid bulk IN/OUT endpoints, opens the interface alternate setting when needed, opens both bulk endpoints, and exposes blocking bulk callbacks with 10-second timeouts and error/disconnect mapping. It does not automatically detach a kernel driver.
- GitHub Actions PS5 SDK run #51 (run ID `50428197913`, commit `5211a70f284f9087d589423eaa240fffabb2d1e3`) passed with the MTP metadata diagnostic linked into the ELF.
- GitHub Actions PS5 SDK run #58 (run ID `50428323787`, commit `1207add674695130105107b75be15c5722cd248f`) passed after adding a bounded MTP root-directory listing to the diagnostic.
- GitHub Actions PS5 SDK run #74 (run ID `50428853610`, commit `0c3755bd600f1134a9b94ece89e399cbd9a27a63`) passed after linking `PosixFileSystemProvider` into the diagnostic ELF and expanding the POSIX probe to compile/link `fstatat`, `fdopendir`, `faccessat`, `linkat`, `renameat`, `unlinkat`, and `fsync` as well as the earlier rooted-open functions.
- GitHub Actions PS5 SDK run #78 (run ID `50429055960`, commit `4c4bb7305470bcba75747b7ccc0056f90e04f799`) passed after adding the FreeBSD `getmntinfo(MNT_NOWAIT)` mount-table API to the compile/link probe and diagnostic ELF. The payload now reports up to eight mounted paths, filesystem types, read-only flags, and basic read/write access checks without registering or modifying any mount. It verified and uploaded [the latest diagnostic ELF](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50429055960/artifacts/17284938798).

### What the diagnostic ELF now does

When run on a compatible PS5 payload loader, the diagnostic:
1. Checks whether `/dev/usbctl` and `/dev/usb` exist and are accessible.
2. Uses `getmntinfo(MNT_NOWAIT)` to report up to eight mount points, filesystem types, read-only flags, and read/write access checks.
3. Uses the FreeBSD UGEN backend to enumerate USB devices and read configuration descriptors.
4. Counts host-mode devices and Still Image/MTP interfaces with bulk IN and OUT endpoints.
5. Attempts to open the selected MTP bulk endpoints without detaching a kernel driver.
6. Attempts an MTP session and requests DeviceInfo, StorageIDs, and StorageInfo for the first storage.
7. Requests the root directory's ObjectHandles and ObjectInfo metadata, bounded by the core's 4,096-entry limit.

It does **not** read file contents, upload files, delete files, or modify phone files. The adapter and metadata/root-listing diagnostic have passed compile/link checks only; the ELF has not yet been run on a PS5.

These results establish compiler, header, and link compatibility for the tested source. They do **not** establish that the PS5 runtime exposes `/dev/usbctl`, `/dev/usb`, or `/dev/ugen*`, that the payload can access those nodes, that the runtime UGEN ioctl ABI matches the vendored FreeBSD backend, or that USB bulk transfers and MTP transactions work on-console.

### Remaining work

1. Run the diagnostic ELF on the actual PS5 with an Android phone connected in MTP/File Transfer mode; record the mount table, device-node access, enumeration, endpoint opening, MTP session, storage metadata, and root listing.
2. If the root listing succeeds, verify the returned names and handles against the phone's visible storage.
3. Select only verified internal/external mount paths and register them with `PosixFileSystemProvider`; confirm read/write permissions and whether each filesystem supports exclusive `linkat` publication and atomic replacement.
4. Test one small download, then one disposable test-file upload, with cancellation and disconnect handling.
5. Connect the MTP session and local filesystem provider to the application lifecycle, then add the controller UI, transfer queue screen, and controller input.

See [the PS5 runtime diagnostic procedure](ps5-runtime-test.md) before running the ELF. The generic POSIX filesystem provider is implemented and passed host sanitizer tests plus PS5 SDK compile/link checks, but no PS5 storage root is registered until its path and permissions are verified on-console. The project is **not yet ready for user file transfers or final console validation**. The latest artifact is a diagnostic payload, not the finished file manager. Runtime USB/MTP and storage access remain unverified until the diagnostic is run on the console.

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
