# Architecture — PS5 homebrew target

## Product target

The deliverable is a PS5 homebrew program for the user's PS5 environment (currently reported as firmware 13.60 with etaHEN). It is not a desktop application, Android app, or PS4 executable.

For implementation planning, the Android phone is treated as connected through a potential PS5 USB Host path. The code proceeds against a transport contract; an experimental adapter now uses the pinned SDK's USB FS ioctls and `/dev/ugen*` discovery. Whether those device nodes, interface operations, and endpoint transfers work on the target firmware remains unverified and must be validated on-console.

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
   - USB Host adapter that fills `MtpTransport` callbacks.
   - PS5 filesystem access and destination-path policy.
   - PS5 logging, timing, and runtime integration.

## MTP protocol flow

1. PS5 USB adapter opens the selected Android MTP interface and bulk endpoints.
2. The adapter supplies blocking bulk read/write callbacks.
3. `MtpSession` sends MTP command containers and validates matching response containers.
4. Higher-level operations query device information, storage IDs/info, object handles, and object metadata.
5. Object data moves in bounded chunks between the phone and PS5 storage.

MTP framing, session transactions, device/storage/object metadata queries, directory listing, GetObject streaming, and SendObjectInfo/SendObject upload are implemented independently from the USB adapter. File-transfer bridge functions now connect those MTP streams to generic readers and atomic writers. Concrete PS5 USB host and rooted-filesystem adapters, runtime storage-root discovery, and the SDL2/DualSense GUI are now implemented and included in the PS5 payload build. They remain experimental until device-node access, ioctl behavior, storage permissions, controller input, and real file transfers are validated on a physical console.

## PS5 build and runtime strategy

Start with a PS5 ELF/payload target using a PS5 payload SDK and a compatible loader. Keep the portable C++ core separate from PS5-specific code. The SDK documentation describes payload/ELF support and notes that full proper application support is not currently available in that SDK; therefore the first milestone should be a PS5 payload prototype, not an assumed standalone PS5 app package.

A host CMake build is only for fast unit tests. It is not the deliverable and does not prove PS5 compatibility.

## Interrupted MTP upload recovery

The append-only journal supports version-1 pending, cleared, and manual-review records plus version-2 pre-creation intent records. A version-2 intent is synced before `SendObjectInfo` and stores the storage ID, parent handle, expected size, destination filename, and device serial. A valid handle is then persisted as a pending record before `SendObject` begins. On provider recreation, every non-cleared record—including a pending record with a formerly valid handle—is treated as unresolved and its handle is discarded: MTP object handles may be reused after reconnect and are never sent to `DeleteObject` from persistent recovery. Before an in-session cleanup attempt, a durable manual-review marker is appended; if that marker cannot be synced, deletion is not attempted. After a restart or an ambiguous cleanup attempt, the provider blocks further uploads until the user inspects the destination and acknowledges; acknowledgement appends a cleared marker and never sends a remote delete.

## Storage safety

- Enumerate storage roots through `FileSystemProvider`; root IDs are opaque and are not constructed from guessed mount paths.
- Use only verified PS5 paths exposed to the homebrew process; do not assume internal or external storage is writable.
- Validate root-relative UTF-8 paths before opening files, then enforce containment again after filesystem resolution in the platform adapter.
- Prevent traversal through symlinks or equivalent filesystem features.
- Write to a private temporary file and publish only after exact-size validation; use atomic rename where the platform supports it.
- Never overwrite an existing destination silently; replacement is an explicit policy.
- Stream large objects and check every partial read/write.
- Treat disconnects and interrupted transfers as recoverable job failures, not successful copies.

## Explicit boundaries

- No PS4 executable, PS4 system-module ID, or PS4 USB ABI is reused by assumption.
- No kernel memory patching or security-flag modification is part of this project.
- No PKG installation/launch feature is in the initial scope.
- Firmware/etaHEN compatibility is not claimed until tested on the target console.
