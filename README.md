# PS5 MTP Explorer

A PS5 homebrew file manager and bidirectional file-transfer project for browsing an Android phone over USB MTP.

## Product target

**The target is a PS5 homebrew ELF/payload**, not a desktop program, Android app, or PS4 port. A host build exists only for platform-independent unit tests.

The Android phone-to-PS5 USB Host connection is treated as available for protocol development. An experimental PS5 adapter now connects the MTP bulk-transfer callbacks to the SDK's USB FS ioctl interface and `/dev/ugen*` device discovery. Its device-node, interface-claim, endpoint-I/O, and runtime behavior still require physical-console validation. No PS4 USB ABI is assumed.

## Planned features

- Browse Android MTP storage and directories.
- Transfer files in both directions: Android → PS5 and PS5 → Android.
- Copy to supported PS5 internal or external storage paths.
- Show transfer progress, speed, cancellation, and clear errors.
- Stream large files with bounded memory.
- Controller-friendly PS5 file-manager interface.
- Archive support may be considered after reliable file transfers.

## Current implementation

- Provider-neutral file, storage-root, browser, and transfer models.
- MTP container parsing, bounded dataset validation, USB bulk transport contracts, session handling, and storage/object enumeration.
- Streamed MTP downloads and uploads with fixed-size buffers, partial-I/O handling, progress, cancellation, and exact-size checks.
- Upload response validation, safe UTF-8/UTF-16LE ObjectInfo handling, same-device cleanup checks, and fail-closed handling for malformed or mismatched responses.
- A rooted POSIX filesystem provider with descriptor-relative traversal, symlink protections, temporary writes, and no-overwrite atomic publication.
- A PS5 USB host adapter, runtime storage-root registry, and SDL2/DualSense GUI payload.
- Cross-provider browsing and file transfers between Android MTP storage and discovered PS5 storage roots.
- A provider-neutral transfer queue with progress, average speed, ETA, cancellation, and partial-result reporting.
- Bounded recursive directory-copy planning and execution, including nested and empty folders, existing-directory reuse, conflict renaming, and configurable depth/entry/job limits.
- Host CI last recorded 39/39 CTest targets passing. The PS5 SDK probe workflow and full Payload SDK build have also passed compilation/link and ELF checks. These results do not replace physical-console testing.

## Remaining work

- Run the diagnostic and GUI payloads on the physical PS5 and record actual firmware/runtime observations.
- Verify Android USB discovery, interface claim/release, bulk endpoints, MTP session, storage listing, reconnect, and clean shutdown on-console.
- Exercise Android-to-PS5 and PS5-to-Android transfers, including nested/empty folders, conflicts, non-ASCII names, zero-byte and large files, cancellation, and destination-full behavior.
- Verify actual internal/external mount visibility, permissions, free-space reporting, temporary-spool capacity, DualSense mappings, rendering, and input polling.
- Persist a version-2 pre-creation upload intent (storage, parent, expected size, filename, and device serial) before SendObjectInfo, then append the existing version-1 pending-handle record after the device returns a handle. The journal reader remains backward-compatible with version-1 pending/cleared records. Any upload record recovered after provider recreation (including a prior pending handle) is converted to a handle-free manual-review state: stale MTP handles are never reused for DeleteObject, even when the device serial matches. A durable manual-review marker is appended before an in-session cleanup attempt; after a crash, the user inspects the destination and acknowledges without a remote delete. Crash-window and journal-I/O fault injection remain outstanding.
- Do not mark the project release-ready until physical-console acceptance checks pass.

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

## License

No project license has been selected yet. All rights reserved by default until a license is added.
