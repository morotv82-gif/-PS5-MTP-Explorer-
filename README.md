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
- MTP container-header encode/decode with bounded length validation.
- Callback-based bulk transport contract.
- MTP OpenSession / CloseSession transaction handling.
- MTP data-in phase for GetDeviceInfo, including Data-container and Response-container validation.
- Bounded DeviceInfo dataset parser with UTF-16LE validation and UTF-8 conversion.
- GetStorageIDs data request and bounded storage-ID dataset parser.
- GetStorageInfo data request and bounded StorageInfo parser, including UTF-16LE description and volume strings.
- GetObjectHandles request (storage ID, format, association) and bounded object-handle list parser.
- GetObjectInfo request and bounded metadata parser for filenames, dates, sizes, formats, dimensions, and parent handles.
- Transactional directory listing: GetObjectHandles followed by GetObjectInfo for each entry, mapped to provider-neutral file entries.
- Fake-transport tests covering partial reads/writes, data phase, malformed operation codes, and a 35,000-byte streamed upload.
- MTP ObjectInfo upload dataset serializer with UTF-8 validation, UTF-16LE encoding (including supplementary Unicode), and safe filename checks.
- High-level `upload_object` orchestration: builds metadata, sends `SendObjectInfo`, validates the returned StorageID/ParentObject/ObjectHandle tuple, then streams `SendObject` content.
- ObjectInfo serializer round-trip tests for ASCII, accented Latin, Arabic, supplementary Unicode, invalid UTF-8, unsafe names, and oversized objects.
- Architecture and roadmap explicitly target PS5 homebrew.

Still pending:
- Safe large-directory limits and robust per-entry error policy; GetObjectHandles returns one dataset and no unsupported pagination is assumed.
- MTP GetObject data-in streaming API (16 KiB bounded buffer; fake-transport tests added, execution not yet confirmed).
- MTP upload ObjectInfo dataset serializer: validates UTF-8 filenames, rejects path separators/control characters, converts UTF-8 to UTF-16LE including surrogate pairs, and checks the standard 32-bit object-size limit.
- SendObjectInfo / SendObject data-out streaming APIs with fixed 16 KiB buffers and cancellation checks.
- PS5 USB adapter binding to the selected PS5 runtime.
- PS5 filesystem adapter and safe destination-path handling.
- PS5 controller UI and packaging.
- On-console build and testing.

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
