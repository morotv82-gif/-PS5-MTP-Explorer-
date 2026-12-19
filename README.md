# PS5 MTP Explorer

A PS5 homebrew file manager and bidirectional file-transfer project for browsing an Android phone over USB MTP.

## Product target

**The target is a PS5 homebrew ELF/payload**, not a desktop program, Android app, or PS4 port. A host build exists only for platform-independent unit tests.

The Android phone-to-PS5 USB Host connection is treated as available for protocol development. The MTP protocol uses a bulk-transfer callback interface; its final adapter must be connected to the PS5 runtime's actual USB API. No PS4 USB ABI is assumed.

## Planned features

- Browse Android MTP storage and directories.
- Transfer files in both directions: Android → PS5 and PS5 → Android.
- Copy to supported PS5 internal or external storage paths.
- Show transfer progress, speed, cancellation, and clear errors.
- Stream large files with bounded memory.
- Controller-friendly PS5 file-manager interface.
- Archive support may be considered after reliable file transfers.

## Current implementation

- Provider-neutral file and transfer models.
- MTP container-header encode/decode with bounded length validation.
- Callback-based bulk transport contract and MTP session transaction handling.
- DeviceInfo, StorageIDs, StorageInfo, ObjectHandles, and ObjectInfo parsers with bounded lengths and UTF-16LE validation.
- Transactional directory listing using GetObjectHandles followed by GetObjectInfo, with a 4,096-entry cap because standard GetObjectHandles has no pagination in this implementation.
- Explicit `ResourceLimit` status and regression coverage for oversized unpaged directory listings.
- MTP GetObject data-in streaming and SendObjectInfo / SendObject data-out streaming APIs, using fixed 16 KiB buffers.
- MTP ObjectInfo upload dataset builder with strict UTF-8 validation, UTF-16LE encoding, and safe filename checks.
- High-level upload orchestration validates the SendObjectInfo response tuple before streaming SendObject.
- Platform-neutral file streaming interfaces with partial-read/partial-write handling, cancellation, progress callbacks, exact-size checks, and temporary-write/commit/abort semantics.
- MTP-to-file and file-to-MTP transfer bridges: `download_mtp_object` writes streamed Android objects through an atomic writer; `upload_file_to_mtp` streams a PS5-side reader into the MTP upload sequence.
- A provider-neutral `FileSystemProvider` contract for enumerating PS5 storage roots, listing directories, opening readers, and creating atomic writers; storage roots are represented by opaque IDs rather than assumed filesystem paths.
- Root-relative path validation rejects traversal components, absolute paths, malformed UTF-8, control characters, and platform-specific separators.
- Host-side fake-transport and in-memory transfer tests are registered in CMake. GitHub Actions run #914 passed all 21 CTest targets; run #915 passed the same 21 targets both normally and under AddressSanitizer + UndefinedBehaviorSanitizer (19 Dec 2026).

## Verification status

- GitHub Actions run #915 passed the normal build and all 21 CTest targets, then passed a separate ASan/UBSan build and all 21 sanitizer CTest targets (42 successful test executions total).
- Directory listings are capped at 4,096 entries; the current policy is fail-fast if an entry's metadata request fails. A recoverable per-entry error policy remains future work.

## Still pending
- Implement and verify the concrete PS5 USB Host adapter. SDK header availability is not proof of a linked, usable USB host backend; see `docs/usb-mtp-research.md`.
- Implement the concrete PS5 filesystem provider with trusted-root acquisition, safe temporary files, collision re-checks, and atomic publication where supported.
- Add the PS5 application/payload entry point, controller UI, lifecycle/logging, and build/package integration.
- Compile with the actual PS5 Payload SDK/toolchain, then perform USB enumeration, MTP, filesystem, and transfer tests on the console.

## Important filesystem safety boundary

The portable path validator is only a first line of defense. A concrete PS5 filesystem adapter must resolve every path beneath an explicitly selected storage root, prevent traversal through symlinks or equivalent filesystem features, and implement temporary-file cleanup. It must not treat lexical validation alone as proof of containment. Existing destinations must not be silently replaced; replacement is an explicit policy passed to the writer.

## PS5 SDK/runtime note

The first deliverable is planned as a PS5 payload/homebrew prototype, not an assumed native PS5 application package. See the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) and [PS5 SDK project](https://github.com/PS5Dev/PS5SDK).

## Repository layout

- `include/mtp_explorer/` — provider-neutral models and MTP interfaces.
- `src/core/` — portable protocol, path validation, and transfer logic.
- `tests/` — host-side unit tests.
- `docs/architecture.md` — PS5 homebrew architecture.
- `docs/ps4-portability-review.md` and `docs/ps4-mtp-protocol-analysis.md` — research documents only. There is no PS4-specific executable, USB adapter, or PS4 source directory.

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

## Verification boundary

The current green CI validates only the portable host core. This repository does **not** yet contain a concrete PS5 USB adapter, concrete PS5 filesystem provider, PS5 application entry point/controller UI, or a PS5-built ELF artifact. Therefore it is not yet a console-test-ready release, and no PS5 compatibility is claimed.

## License

No project license has been selected yet. All rights reserved by default until a license is added.
