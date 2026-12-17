# Roadmap

## Project target

This is a **PS5 homebrew project**, not a generic desktop MTP utility and not a PS4 port. Development proceeds on the working assumption that the PS5 USB Host connection to the Android phone is available. The USB transport is represented by a narrow callback contract so the MTP protocol and file operations can be developed without repeatedly revisiting connection feasibility.

The eventual deliverable must be built for a PS5 homebrew runtime/loader. A host build is for unit tests only and is not the product.

## Phase 0 — repository and research
- [x] Create project repository and record scope.
- [x] Inspect the PS5 Payload SDK README and kernel header.
- [x] Review upstream PS4 MTP Explorer: reuse protocol/descriptor-selection logic as reference; PS4 USB adapter is not portable to PS5.
- [x] Inspect upstream MTP framing, session, descriptor selection, copy safety, and transfer-rate logic in detail.
- [x] Record the PS5 homebrew target and assume the USB transport is available for implementation.
- [ ] Bind the transport callbacks to the actual PS5 USB Host API/runtime selected for the user's setup.

## Phase 1 — platform-independent protocol foundation
- [x] Add provider-neutral file-entry data model.
- [x] Add transfer-job state model.
- [x] Add provider interfaces for device enumeration, MTP objects, and PS5 storage.
- [x] Add bounded MTP container-header codec and tests.
- [x] Add callback-based bulk transport contract.
- [x] Add MTP OpenSession / CloseSession transaction flow.
- [x] Add fake-transport tests for partial reads/writes and session transaction framing.
- [x] Add MTP data-in phase for GetDeviceInfo with Data/Response validation.
- [x] Add bounded DeviceInfo dataset parser with UTF-16LE surrogate validation.
- [x] Add GetStorageIDs data request and bounded StorageIDs parser.
- [x] Add GetStorageInfo data request and bounded StorageInfo parser (fixed-width fields and UTF-16LE strings).
- [x] Add GetObjectHandles request with all three parameters and bounded handle-list parser.
- [x] Add GetObjectInfo request and bounded metadata parser (fixed fields plus four UTF-16LE strings).
- [x] Map MTP object metadata to provider-neutral file entries.
- [x] Add transactional directory listing orchestration using handles and per-object metadata.
- [ ] Add safe large-directory limits and robust per-entry error policy; GetObjectHandles returns one dataset, so no unsupported pagination is assumed.
- [x] Add GetObject data-in streaming API with a fixed 16 KiB buffer, partial-read handling, response validation, and cancellation/sink-error fail-safe.
- [x] Add fake-transport streaming tests for GetObject success, cancellation, and sink failure (execution pending).
- [x] Add SendObjectInfo command/data phase with storage and parent parameters.\n- [x] Add SendObject data-out streaming API with a fixed 16 KiB buffer, known-size source callback, cancellation, and response validation.\n- [x] Add fake-transport upload framing test for SendObjectInfo and a 35,000-byte SendObject stream.

Host validation is separate from the PS5 product build. The fake-transport tests for the data-in and data-out paths are committed. A GitHub Actions host build/test workflow has been added; its first run is not yet confirmed. PS5 compilation and console execution remain unverified.

## Phase 2 — PS5 USB transport integration
- [ ] Implement the PS5 USB Host adapter behind `MtpTransport` callbacks.
- [ ] Enumerate attached Android devices and identify the MTP interface/endpoints.
- [ ] Handle detach, timeout, short transfer, and cancellation safely.
- [ ] Verify session open/close against the Android phone on the PS5.

## Phase 3 — MTP browsing and transfers
- [ ] List phone storage volumes.
- [ ] Browse directories and parse object metadata.
- [ ] Stream Android-to-PS5 file downloads.
- [ ] Stream PS5-to-Android file uploads.
- [ ] Add progress, speed, cancellation, conflict handling, and integrity checks.
- [ ] Support large files without buffering entire objects in memory.

## Phase 4 — PS5 integration and UI
- [ ] Select and pin the PS5 SDK/runtime and loader target.
- [ ] Implement PS5-side filesystem access with verified allowed paths.
- [ ] Build a controller-friendly PS5 file-manager interface.
- [ ] Package as a PS5 homebrew ELF/payload or another verified PS5 homebrew format.
- [ ] Test on the user's PS5 environment and document exact compatibility.

## Release criteria

A feature is marked complete only after it has been built and tested on the target PS5 environment. Host tests do not prove PS5 compatibility. No PS4 binary, PS4 ABI, or PS4 system module is assumed to work on PS5.
