# Architecture — PS5 homebrew target

## Product target

The deliverable is a PS5 homebrew program for the user's PS5 environment (currently reported as firmware 13.60 with etaHEN). It is not a desktop application, Android app, or PS4 executable.

For implementation planning, the Android phone is treated as already connected through a working PS5 USB Host path. The code therefore proceeds against a transport contract rather than blocking on proving whether a physical link can exist. The final adapter still must be bound to the actual PS5 runtime API and validated on-console.

## Layers

1. **PS5 presentation layer**
   - Controller-friendly device, storage, and directory navigation.
   - Transfer queue, progress, speed, cancellation, and actionable errors.
   - UI framework/runtime must be selected from what is actually available to PS5 homebrew; do not assume PS4 UI APIs or a full native application framework.

2. **Application services**
   - File-browser state and navigation.
   - Transfer queue and cancellation.
   - Conflict handling (skip / rename / replace only after confirmation).
   - Streaming copy orchestration; do not buffer entire files in RAM.

3. **Protocol and provider layer**
   - `MtpSession`: MTP transaction IDs and session lifecycle.
   - MTP container codec and bounded payload parsers.
   - `MtpTransport`: bulk IN/OUT callbacks supplied by the PS5 USB adapter.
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

MTP container framing and the initial OpenSession/CloseSession transaction path are implemented independently from the USB adapter. Full data-phase operations and object parsers are still pending.

## PS5 build and runtime strategy

Start with a PS5 ELF/payload target using a PS5 payload SDK and a compatible loader. Keep the portable C++ core separate from PS5-specific code. The SDK documentation describes payload/ELF support and notes that full proper application support is not currently available in that SDK; therefore the first milestone should be a PS5 payload prototype, not an assumed standalone PS5 app package.

A host CMake build is only for fast unit tests. It is not the deliverable and does not prove PS5 compatibility.

## Storage safety

- Use only verified PS5 paths exposed to the homebrew process.
- Do not assume that all internal or external storage paths are writable.
- Stream large objects and check every partial read/write.
- Never overwrite an existing destination silently.
- Treat disconnects and interrupted transfers as recoverable job failures, not successful copies.

## Explicit boundaries

- No PS4 executable, PS4 system-module ID, or PS4 USB ABI is reused by assumption.
- No kernel memory patching or security-flag modification is part of this project.
- No PKG installation/launch feature is in the initial scope.
- Firmware/etaHEN compatibility is not claimed until tested on the target console.
