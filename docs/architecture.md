# Architecture — PS5 homebrew target

## Product target

The deliverable is a PS5 homebrew program for the user's PS5 environment (currently reported as firmware 13.60 with etaHEN). It is not a desktop application, Android app, or PS4 executable.

For implementation planning, the Android phone is treated as already connected through a working PS5 USB Host path. The code therefore proceeds against a transport contract rather than blocking on proving whether a physical link can exist. The final adapter still must be bound to the actual PS5 runtime API and validated on-console.

## Layers

1. **PS5 presentation layer**
   - Controller-friendly device, storage, and directory navigation, driven by provider-neutral browser state.
   - Transfer queue, progress, speed, cancellation, and actionable errors.
   - UI framework/runtime must be selected from what is actually available to PS5 homebrew; do not assume PS4 UI APIs or a full native application framework.

2. **Application services**
   - File-browser state and navigation through the provider-neutral `FileBrowserModel`.
   - Transfer queue and cancellation.
   - Conflict handling (skip / rename / replace only after confirmation).
   - Streaming copy orchestration; do not buffer entire files in RAM.

3. **Protocol and provider layer**
   - `MtpSession`: MTP transaction IDs and session lifecycle.
   - MTP container codec and bounded payload parsers.
   - `MtpTransport`: bulk IN/OUT callbacks supplied by the PS5 USB adapter.
   - `download_mtp_object` and `upload_file_to_mtp`: bridge MTP streams to generic file readers and atomic writers.
   - `FileSystemProvider`: enumerates opaque storage roots and creates file readers/atomic writers for a selected PS5 root.
   - `DeviceProvider`, `MtpProvider`, and `StorageProvider`: application-facing interfaces.

4. **PS5 platform layer**
   - Candidate FreeBSD UGEN 2.0 USB Host adapter that fills `MtpTransport` callbacks; compile/link verified, runtime behavior still needs PS5 validation.
   - `PosixFileSystemProvider` for explicitly registered trusted storage roots; host tests and PS5 compile/link checks pass, but actual PS5 root paths and permissions are not yet registered or verified.
   - Read-only mount discovery through FreeBSD `getmntinfo(MNT_NOWAIT)` in the diagnostic payload; mount paths are reported for later explicit root selection, not auto-registered.
   - PS5 logging, timing, and runtime integration.

## MTP protocol flow

1. PS5 USB adapter opens the selected Android MTP interface and bulk endpoints.
2. The adapter supplies blocking bulk read/write callbacks.
3. `MtpSession` sends MTP command containers and validates matching response containers.
4. Higher-level operations query device information, storage IDs/info, object handles, and object metadata.
5. Object data moves in bounded chunks between the phone and PS5 storage.

MTP framing, session transactions, device/storage/object metadata queries, directory listing, GetObject streaming, and SendObjectInfo/SendObject upload are implemented independently from the USB adapter. File-transfer bridge functions connect those MTP streams to generic readers and atomic writers. The UGEN USB adapter is implemented and compiled, but it has not yet been exercised on a PS5. The POSIX filesystem provider is implemented and tested on the host; the diagnostic can now enumerate mount points, but actual PS5 storage-root selection, permissions, and filesystem publication semantics remain pending.

## PS5 build and runtime strategy

Start with a PS5 ELF/payload target using a PS5 payload SDK and a compatible loader. Keep the portable C++ core separate from PS5-specific code. The SDK documentation describes payload/ELF support and notes that full proper application support is not currently available in that SDK; therefore the first milestone should be a PS5 payload prototype, not an assumed standalone PS5 app package.

A host CMake build is only for fast unit tests. It is not the deliverable and does not prove PS5 compatibility.

## Storage safety

- Enumerate storage roots through `FileSystemProvider`; root IDs are opaque and are not constructed from guessed mount paths.
- Use only verified PS5 paths exposed to the homebrew process; do not assume internal or external storage is writable.
- Validate root-relative UTF-8 paths before opening files, then enforce containment again after filesystem resolution in the platform adapter.
- Prevent traversal through symlinks or equivalent filesystem features.
- Write to a private temporary file and publish only after exact-size validation; new files use exclusive publication, and approved replacements use revalidated atomic rename.
- Never overwrite an existing destination silently; replacement is an explicit policy.
- Stream large objects and check every partial read/write.
- Treat disconnects and interrupted transfers as recoverable job failures, not successful copies.

## Explicit boundaries

- No PS4 executable, PS4 system-module ID, or PS4 USB ABI is reused by assumption.
- No kernel memory patching or security-flag modification is part of this project.
- No PKG installation/launch feature is in the initial scope.
- Firmware/etaHEN compatibility is not claimed until tested on the target console.
