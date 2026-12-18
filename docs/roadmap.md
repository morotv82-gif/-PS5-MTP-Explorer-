# PS5 MTP Explorer

A PS5 homebrew file manager and bidirectional file-transfer project for browsing an Android phone over USB MTP.

## Product target

**The target is a PS5 homebrew ELF/payload**, not a desktop program, Android app, or PS4 port. The initial runtime target is a compatible PS5 payload loader in the user's jailbroken PS5 environment. A host build exists only for unit tests.

For development, the Android phone-to-PS5 USB Host connection is treated as available. The MTP protocol uses a PS5 USB FS ioctl-backed bulk-transfer adapter. SDK compile/link probes pass, but device-node access, interface claiming, endpoint I/O, and phone enumeration still require physical-console verification.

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
- Storage-root validation before exposing provider results to the browser: bounded root count, unique opaque IDs, nonempty safe display labels, and valid root kinds.
- FIFO transfer queue model with stable numeric IDs, one active transfer, progress validation, completion/failure/cancellation, and pending-count tracking.
- Transfer-rate meter that reports average bytes/second and ETA from caller-supplied monotonic timestamps, with validation for backwards samples and overflow-safe calculations.
- Controller-facing transfer queue view model for selection, FIFO start, and cancellation of pending or active transfers.
- Transfer coordinator connects queue progress with average speed and ETA snapshots for the active job; platform I/O remains separate.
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
- MTP ObjectInfo upload dataset builder with strict UTF-8 validation and UTF-16LE encoding.
- High-level upload orchestration validates the SendObjectInfo response tuple before streaming SendObject.
- The newer MTP wire provider has a streaming upload writer: it stages the source to a temporary spool, resolves and validates the remote parent, rejects collisions/overwrite, sends SendObjectInfo, validates its response tuple, then streams SendObject.
- Commit-phase progress is reported only after MTP payload chunks have been written to the transport; cancellation is passed into the wire streaming loop.
- Incomplete MTP uploads retain their remote object handle. Before cleanup after reconnect, the provider compares the MTP DeviceInfo serial number; a mismatch or missing serial requires explicit same-device confirmation. The incomplete object is hidden from listings and further uploads are blocked until cleanup is resolved.
- Provider-level fake-transport coverage exercises SendObjectInfo/SendObject, transmitted payload, invalid-path and oversized-file rejection, deferred progress, and same-device cleanup confirmation.
- A composite provider namespaces Android and PS5 roots, allowing one browser and copy service to work across both providers.
- A PS5 storage registry probes `/data`, `/mnt/ext0`, `/mnt/ext1`, and `/mnt/usb0` through `/mnt/usb7` at runtime. It exposes only openable directories and marks a root writable only when access checks and a no-overwrite hard-link probe succeed.
- An SDL2 PS5 GUI is built against a pinned PS5 SDL fork. It supports DualSense navigation, Android MTP and PS5 root browsing, and single-file cross-root copy with rename-on-conflict, byte progress, and Circle cancellation.
- The GUI attempts best-effort cleanup of a pending incomplete MTP upload before exit; it will not delete against a device whose serial differs from the original upload target.
- Reconnect recovery is covered end-to-end in the host fake transport: a simulated write failure after SendObjectInfo leaves a pending object handle, the session is reinitialized, and the provider deletes the incomplete object before resuming storage enumeration.
- Storage access capability values 0 (read/write) and 2 (read/write-delete) are treated as writable; value 1 remains read-only.
- Failed SendObject responses now trigger a DeleteObject cleanup attempt when the MTP session is still synchronized. If the connection is lost mid-payload, the provider retains the created object handle and retries cleanup before its next browse/transfer operation after the session is re-established.
- Cancellation after the final SendObject payload byte consumes the device response first, preserving the MTP transaction channel so the incomplete object can be deleted safely.
- ObjectHandles datasets are now parsed incrementally into caller-owned handle storage rather than first being copied into the 16 KiB dataset scratch buffer; host coverage includes a 5,000-entry directory and a capacity-overflow case that drains the response without poisoning the session.
- Per-object ObjectInfo failures that do not desynchronize the MTP session are shown as non-actionable `Unavailable object #...` entries instead of aborting the entire directory listing.
- ObjectInfo entries are checked against the current storage and parent directory before being exposed; mismatched metadata is downgraded to an unavailable placeholder.
- MTP's `0xffffffff` compressed-size sentinel is exposed as unknown size rather than a misleading 4 GiB value; copy operations can reject unknown-size sources safely.
- A portable controller-button edge mapper now converts caller-supplied verified masks into logical browser actions, prevents repeated actions while a button remains held, and defines deterministic priority for simultaneous presses. The PS5-specific pad ABI and actual button masks remain unverified.
- Generic file streaming with bounded buffers, partial I/O, cancellation, progress, exact-size checks, and temporary-write/commit/abort semantics.
- Safe file-copy planning with writable-root checks, regular/readable/known-size source validation, path validation, and explicit skip/rename/replace conflict policies; rename preserves filename extensions and never silently overwrites.
- Provider-to-provider file-copy service opens a source reader and destination atomic writer, then streams through the bounded copy engine with cancellation and progress callbacks; rejects a same-provider same-root self-copy.
- The copy service now enforces source eligibility itself: directory/unknown entries are rejected as non-files, and entries not marked readable fail with `PermissionDenied` before opening a reader. Dedicated tests cover both guards.
- File-copy operations now have a TransferManager-compatible task adapter. The queued operation preserves source/destination context, progress, cancellation, conflict policy, and final copy result; Skip conflicts must be resolved before enqueueing.
- A rooted POSIX FileSystemProvider now enumerates caller-supplied trusted directory descriptors, lists regular files/directories without following symlinks, opens regular files beneath the root, and publishes temporary files atomically. No-overwrite publication uses linkat to close the collision race; replacement uses renameat.
- Explicit conflict planning is checked against the current destination listing; the platform atomic writer must re-check collisions at commit time to close time-of-check/time-of-use races.
- MTP-to-filesystem and filesystem-to-MTP bridge functions, plus a provider-neutral PS5 storage-root/filesystem adapter contract.
- Path validation and bridge tests for streamed download, size mismatch, and traversal rejection.
- POSIX rooted-file opening through a trusted directory file descriptor: descriptor-relative `openat` traversal applies `O_NOFOLLOW` to every path component, with host tests rejecting parent traversal and intermediate/final symlink escapes. This is a host-side POSIX reference implementation; PS5 SDK compatibility is not yet established.
- File-to-MTP upload bridge tests for partial source reads, progress, cancellation, metadata-response mismatch, source failure, and zero-byte files.
- Provider-neutral file-browser state for root selection, directory navigation, refresh, stable selection, and controller-style movement.
- Architecture and roadmap explicitly target PS5 homebrew.

## Verification status

- GitHub Actions run 50193983259 (run #128) passed configure, build, and all 19 CTest targets after adding failure-injection coverage.
- GitHub Actions run 50194879473 (run #132) passed configure, build, and all 20 CTest targets after adding the dedicated safe-relative-path validation suite; `safe_path_test` passed.
- GitHub Actions run 50195207379 (run #138) passed configure, build, and all 21 CTest targets after adding the POSIX rooted-filesystem helper and symlink-escape tests; `posix_rooted_fs_test` passed.
- GitHub Actions Host tests run #451 passed configure, build, and all 34 CTest targets, including the rooted POSIX provider, large-directory streaming, per-entry metadata fallback, unknown-size handling, controller input edge mapping, queued provider-to-provider copy, SendObject failure cleanup, and reconnect cleanup of an interrupted upload.
- GitHub Actions Host tests run #509 passed configure, build, and all 35 CTest targets after adding provider-neutral copy-source type/readability guards; `file_copy_service_test` passed.
- GitHub Actions PS5Dev SDK POSIX and MTP probes run #362 passed the pinned PS5Dev SDK build, POSIX/USB ioctl/MTP codec compile-link probes, and ELF checks for the copy-source validation change.
- GitHub Actions PS5 Payload SDK Full C++ Core Build run #57 passed with pinned Payload SDK v0.50 and SDL fork: the updated core, diagnostic payload, and interactive GUI all compiled/linked, ELF checks passed, and both payload artifacts were uploaded.
- GitHub Actions PS5Dev SDK POSIX and MTP probes run #304 passed the pinned SDK build, compile/link probes, ELF-format checks, and artifact generation for POSIX, USB ioctl, and MTP codec/dataset components. These remain targeted probes, not a complete application build.
- GitHub Actions PS5 Payload SDK Full C++ Core Build run #11 passed with the pinned ps5-payload-dev SDK v0.50: all core translation units and the PS5 USB adapter compiled, the complete core was force-linked into an ELF, the diagnostic payload ELF passed format checks, and the artifact `ps5-mtp-diagnostic-payload` was uploaded.
- The expanded file-transfer tests now cover cancellation after the final data byte, source read failure, destination begin/write failure, and commit failure; every failure after a successful begin must abort the temporary destination.

Still pending:
- Validate large-directory behavior and the fixed GetObjectHandles dataset limits on actual MTP devices; the implementation does not assume unsupported pagination.
- Expand fake-transport coverage for cancellation during a multi-chunk SendObject and additional malformed device responses.
- MTP SendObjectInfo/SendObject is not an atomic remote publish. Best-effort DeleteObject cleanup and same-device identity checks are implemented, but a process crash can lose the in-memory pending handle; persistent recovery metadata and on-device reconciliation remain future hardening.
- Verify that the PS5 runtime provides a writable temporary-file location for the upload spool; host tests cannot prove this on-console behavior.
- Verify the existing PS5 USB FS ioctl adapter on-console: USB device-node discovery, interface claim/release, bulk endpoint reads/writes, timeout behavior, and reconnect handling.
- The inspected PS5SDK `include/sys/fcntl.h` declares `openat` when BSD or POSIX.1-2008 visibility is enabled, while `O_NOFOLLOW` and `O_DIRECTORY` are guarded by `__BSD_VISIBLE`. Added an opt-in `ps5_sdk_posix_probe` target (`-DMTP_EXPLORER_BUILD_PS5_POSIX_PROBE=ON`) that checks those flags and forces link references to `openat`, `dup`, and `close`; it must be built with the actual PS5 SDK toolchain. Header inspection alone is not a successful compatibility test. Runtime behavior still requires target verification.
- Run the optional POSIX probe with the actual PS5 SDK toolchain; resolve feature-visibility or missing-symbol failures before enabling the rooted helper in a console build.
- Verify the existing PS5 storage registry's candidate mount paths and trusted root-FD acquisition on the actual console; path presence and write permissions remain runtime-dependent.
- Verify internal/external storage visibility and write permissions on the actual console.
- Integrate the existing FIFO transfer queue/rate model into the GUI; the current visible copy flow is synchronous and does not yet expose a multi-job queue, speed, or ETA.
- Verify the PS5 controller pad ABI and actual button masks on-console; the portable edge mapper and SDL input path compile, but the mapping is not runtime-confirmed.
- Run the read-only MTP diagnostic ELF on the physical PS5 and confirm USB enumeration, MTP session setup, storage listing, and clean shutdown.
- On-console upload/download tests, storage permission checks, and final packaging.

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


## Runtime compatibility diagnostics (new)

The portable runtime-capability evaluator now derives conservative feature readiness from observations supplied by the PS5 adapter:

- SDL video initialization and controller availability are reported independently.
- MTP connectivity is reported from the active USB/MTP connection state.
- Local root and writable-root counts come from the runtime storage registry.
- The temporary-spool probe creates a C runtime temporary file, writes a marker byte, flushes, rewinds, reads it back, and closes it.
- The GUI displays a compact runtime line including local roots, writable roots, MTP, temporary spool, and whether each transfer direction has its basic prerequisites.
- An inconsistent writable-root count fails closed.

These diagnostics are capability observations, not firmware identification. They do not infer or claim compatibility with firmware 13.60. A successful one-byte spool probe also does not prove that enough temporary storage exists for a large upload. Each actual transfer still relies on provider-level permission, size, collision, and I/O checks.

The evaluator and temporary-spool probe are covered by the new `runtime_compatibility_test` host test. The PS5 SDK build compiles the same code into the GUI payload. Physical-console validation is still required for all reported capabilities.

- GitHub Actions Host tests run #518 passed configure, build, and all 36 CTest targets after adding `runtime_compatibility_test`; the new test covers capability gating, inconsistent root-count fail-closed behavior, and the temporary-spool round trip. Run: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50346714636
- GitHub Actions PS5 Payload SDK Full C++ Core Build run #61 passed with the runtime diagnostic module integrated into the GUI; all core translation units, the diagnostic payload, and the interactive GUI compiled/linked and the ELF checks passed. Run: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50346633809
- GitHub Actions PS5 SDK POSIX and MTP probes run #371 passed after the CMake/core changes. Run: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50346714621


## PS5 GUI transfer queue integration (new)

The interactive GUI now uses the existing provider-neutral `TransferManager` as its execution queue:

- Square on a regular file enqueues one file-copy job.
- Square on a directory enumerates its direct children and enqueues up to 256 readable, size-known regular files.
- Folder batches currently copy direct child files flat into the selected destination root. Nested folders are skipped; recursive tree copy and folder structure preservation are not implemented.
- Destination names are planned with the non-overwriting Rename policy and reserved across the batch before any job runs.
- Jobs execute serially. The progress screen shows the current job index/name, per-file byte progress, average bytes/second, remaining queued bytes, a rough queue ETA, and up to five pending destination paths.
- Holding Circle cancels the active operation; remaining pending jobs are cancelled. A poisoned MTP session stops the batch rather than attempting further transfers.
- The queue currently runs synchronously on the GUI thread. The progress screen continues to render and poll cancellation, but browsing and adding more jobs are unavailable until the batch completes.

Validation for the queue-enabled GUI source:
- Host Tests run #527 passed all 36 CTest targets: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50348773104
- PS5 SDK POSIX and MTP probes run #380 passed: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50348773366
- PS5 Payload SDK Full C++ Core Build run #67 passed compilation, linking, ELF verification, and artifact upload: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50348773312

The generated GUI and diagnostic ELF files are ELF64 PIE x86-64 payloads. This is build verification only; USB enumeration, rendering, controller input, storage access, and transfers still need physical-console testing.


## Recursive directory-copy milestone (in progress)

The provider-level directory-creation foundation and a bounded iterative recursive-copy preflight planner are implemented. The GUI still uses the older flat direct-file batch; recursive execution and GUI integration are not implemented yet.

### Implemented provider foundation

- Added `FileSystemProvider::create_directory(root_id, relative_path)`. Its default implementation returns `NotImplemented` so older/custom providers fail safely until they opt in.
- POSIX provider creates directories relative to trusted root descriptors. Parent traversal uses the existing no-follow rooted opener; the final component is inspected with `AT_SYMLINK_NOFOLLOW`, created with `mkdirat`, and re-opened with `O_DIRECTORY | O_NOFOLLOW` for verification.
- Existing directories are accepted idempotently. Existing files and symlinks are not treated as directories.
- Read-only roots are rejected before filesystem mutation.
- Composite provider forwards directory creation only through the matching opaque namespace.
- MTP provider resolves and validates the parent path, checks the storage's write capability and destination-name collisions, sends an ObjectInfo dataset with Association format and Generic Folder association, and validates all three SendObjectInfo response parameters (storage ID, parent handle, returned object handle).
- ObjectInfo dataset builder now supports zero-length generic-folder associations while retaining the existing strict UTF-8 filename validation. Ordinary file metadata remains unchanged.

### Added test coverage

- POSIX provider tests cover nested directory creation, idempotent existing directories, file conflicts, symlink traversal rejection, parent-path escape rejection, and read-only roots.
- Composite provider tests verify namespace-correct forwarding.
- MTP ObjectInfo dataset tests verify folder format, zero size, Generic Folder association, parser round-trip, rejection of malformed association metadata, and valid supplementary-plane UTF-8 filenames using explicit byte sequences.

The MTP operation is covered at the ObjectInfo dataset level; a full fake-transport test of SendObjectInfo response mismatches is still required. The new provider operations have not yet been verified by a fresh CI run after these commits.

### Recursive planner implemented; execution remains

- Added `plan_directory_copy`, an iterative traversal using an explicit pending-directory vector rather than recursive C++ calls.
- Enforces configurable maximum depth, total entries, and file-job count; checks cancellation during planning.
- Validates each provider-returned entry path against its parent and name, tracks visited source directories, and rejects repeated/malformed paths.
- Preserves relative directory structure in destination paths and returns new destination directories in parent-first order; existing destination directories are reused.
- Preflights file conflicts with the non-overwriting Rename policy and reserves planned names across the entire tree.
- Unsupported, unreadable, unknown-size, or unsafe-name entries are skipped with per-entry reasons; directory-vs-file conflicts fail the plan.
- Planning does not mutate the destination. It produces directory and file lists for a later executor.

### Sequential execution foundation implemented

- Added `execute_directory_copy_plan`: creates all planned directories parent-first, then streams each planned file through the existing bounded `copy_file_between_roots` service.
- Checks cancellation before each directory and file. A failure stops later work and reports the failed destination path plus whether any prior work remains on disk; completed files/directories are deliberately not rolled back.
- Reuses the planner-selected destination basename and relies on the destination atomic writer to reject a race-time collision rather than overwrite.
- Host tests cover directory creation order, cancellation before mutation, and failure reporting. Full file execution still needs integration coverage with a destination provider that supports directory creation and atomic writes.

### PS5 GUI recursive folder-copy integration

- The GUI now routes selected folders through the bounded recursive planner instead of the previous flat direct-child batch.
- GUI limits are 32 directory levels, 4,096 total entries, and 256 file jobs per batch.
- New destination directories are created parent-first before file jobs are queued; existing destination directories are reused.
- Each planned file retains its source-relative path and destination subdirectory. Planner-selected renamed basenames are passed into the existing TransferManager-compatible file-copy task.
- File jobs run serially through the existing FIFO TransferManager and progress screen. Hold Circle cancellation is polled during directory creation and file streaming; a poisoned MTP session stops the remaining batch.
- Unsupported/unreadable/unknown-size entries are counted as skipped. Completed files and created directories are not rolled back after cancellation or a later failure.
- The selected folder's contents are copied into the chosen destination root; nested subdirectories are preserved, while the selected folder itself is not added as an extra wrapper directory.

Validation:
- Host Tests run #561 passed all 37 CTest targets, including `directory_copy_planner_test`: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50354705988
- PS5 SDK POSIX and MTP probes run #414 passed: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50354705832
- PS5 Payload SDK Full C++ Core Build run #85 passed: all 286 build steps completed, GUI and diagnostic ELF files passed ELF64/x86-64 checks, and both payload artifacts uploaded: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50354705836

Still required:
- Add end-to-end executor tests for nested file payloads, failure after one completed file, and cancellation during a file transfer.
- Verify directory creation, MTP folder semantics, nested file transfers, and cancellation on the physical PS5 with a real Android phone.
- Confirm storage capacity and large-tree performance on-console; host/SDK builds do not prove runtime behavior or firmware 13.60 compatibility.
- Skip unsupported entry kinds and unreadable files with a visible per-entry reason; do not silently count them as copied.
- On cancellation or provider failure, stop scheduling new work, retain already completed files, and report the exact partial result. Do not attempt unsafe rollback of completed files.
- Keep bounded memory: store a bounded traversal/queue plan and stream file contents through the existing copy service.

### Acceptance tests still required

- Empty directory and deeply nested directory trees.
- Depth and total-entry limits, including adversarially large trees.
- Names containing spaces and non-ASCII bytes.
- Existing destination directory (reuse), existing file, and symlink conflicts.
- Read-only destination and directory-creation failure at an intermediate level.
- Cancellation between directory creation and file transfer, and during a file transfer.
- MTP folder-creation responses with mismatched storage ID, parent handle, or object handle.
- Confirm that every created path remains beneath the selected root and no existing file is overwritten.

The GUI should switch from the current flat batch to recursive mode only after the planner, provider-level tests, fake MTP response tests, and host suite pass, followed by a fresh full PS5 SDK build. Physical-console validation remains a separate requirement.
