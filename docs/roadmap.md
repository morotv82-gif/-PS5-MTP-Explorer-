# Roadmap

## Phase 0 — repository and research
- [x] Create project repository and record scope.
- [x] Inspect the PS5 Payload SDK README and kernel header.
- [x] Record that the inspected SDK kernel header does not expose a documented Sony USB-host / MTP API.
- [x] Find FreeBSD libusb/libusb20 and USB-stack headers in the PS5 Payload SDK tree.
- [ ] Verify whether the matching libusb/libusb20 implementation is linked and usable from a PS5 payload.
- [x] Review upstream PS4 MTP Explorer: reuse protocol/descriptor-selection logic as reference; PS4 USB adapter is not portable to PS5.
- [x] Inspect upstream MTP framing, session, descriptor selection, copy safety, and transfer-rate logic in detail.
- [ ] Verify USB device-node/ioctl access in the target homebrew environment.

## Phase 1 — platform-independent foundation
- [x] Add provider-neutral file-entry data model.
- [x] Add transfer-job state model.
- [x] Add initial unit tests for transfer state transitions.
- [x] Add a portable CMake build definition.
- [x] Add provider interfaces for device enumeration, MTP objects, and PS5 storage.
- [x] Add an initial bounded MTP container-header codec and unit tests.
- [ ] Add full MTP container payload parsing, transaction/session state, and structured diagnostics.
- [ ] Add structured diagnostic logging and transfer speed accounting.

Host validation: the earlier transfer-job core compiled with C++17 and passed. The newly added MTP container codec also compiled with `-std=c++17 -Wall -Wextra -Werror -pedantic` and passed focused round-trip, little-endian, invalid-type, short-header, and size-limit checks. The full CMake/CTest suite and PS5 SDK build have not been run; console behavior remains unverified.

## Phase 2 — USB and MTP proof of concept
- [ ] Confirm a usable PS5 USB transport/API and ABI for the target (do not assume PS4 libSceUsbd ABI applies).
- [ ] Implement the MTP protocol layer independently, using upstream research as a reference.
- [ ] Enumerate USB devices from the PS5 homebrew process.
- [ ] Read descriptors and identify the Android MTP interface and endpoints.
- [ ] Establish and close an MTP session reliably.
- [ ] List a small directory and read one test file.
- [ ] Validate disconnect, timeout, and error handling.

## Phase 3 — storage and transfers
- [ ] Determine supported PS5 destination paths and permissions.
- [ ] Copy a test file from Android to PS5 storage.
- [ ] Copy a test file from PS5 storage to Android.
- [ ] Add progress, speed, cancellation, and integrity checks.

## Phase 4 — user interface and hardening
- [ ] Select a verified PS5 homebrew UI/runtime approach.
- [ ] Build the file-manager interface.
- [ ] Add safe conflict handling and clear error messages.
- [ ] Test large files and interrupted transfers.
- [ ] Document verified firmware / environment combinations.

## Release criteria

A feature is marked complete only after it has been built and tested on the target environment. Planned items are not compatibility claims.
