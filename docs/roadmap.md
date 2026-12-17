# Roadmap

## Phase 0 — repository and research
- [x] Create project repository and record scope.
- [x] Inspect the PS5 Payload SDK README and kernel header.
- [x] Record that the inspected SDK header does not expose a documented USB-host / MTP API.
- [ ] Identify a verifiable USB-host interface in the target homebrew environment.

## Phase 1 — platform-independent foundation
- [x] Add provider-neutral file-entry data model.
- [x] Add transfer-job state model.
- [x] Add initial unit tests for transfer state transitions.
- [x] Add a portable CMake build definition.
- [x] Add provider interfaces for device enumeration, MTP objects, and PS5 storage.
- [ ] Add structured diagnostic logging and transfer speed accounting.

Portable transfer-core smoke test: compiled with C++17 and passed on a host environment. PS5 SDK build and console test remain unverified.\n\n## Phase 2 — USB and MTP proof of concept
- [ ] Enumerate USB devices from the PS5 homebrew process.
- [ ] Identify the Android MTP interface and endpoints.
- [ ] Establish and close an MTP session reliably.
- [ ] List a small directory and read one test file.
- [ ] Validate disconnect, timeout, and error handling.

## Phase 3 — storage and transfers
- [ ] Determine supported PS5 destination paths and permissions.
- [ ] Copy a test file from Android to PS5 storage.
- [ ] Copy a test file from PS5 storage to Android.
- [ ] Add progress, speed, cancellation, and integrity checks.

## Phase 4 — user interface and hardening
- [ ] Build the file-manager interface.
- [ ] Add safe conflict handling and clear error messages.
- [ ] Test large files and interrupted transfers.
- [ ] Document verified firmware / environment combinations.

## Release criteria

A feature is marked complete only after it has been built and tested on the target environment. Planned items are not compatibility claims.
