# Roadmap

## Phase 0 — repository and research
- [x] Create project repository.
- [x] Record project scope and current unknowns.
- [ ] Confirm target PS5 homebrew SDK and build environment.
- [ ] Identify verifiable USB-host capabilities.

## Phase 1 — platform-independent foundation
- [ ] Define device, file, storage, and transfer data models.
- [ ] Define provider interfaces for MTP and PS5 storage.
- [ ] Implement transfer-queue state logic with tests.
- [ ] Add structured diagnostic logging.

## Phase 2 — USB and MTP proof of concept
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
