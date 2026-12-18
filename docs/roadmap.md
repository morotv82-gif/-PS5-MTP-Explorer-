# PS5 MTP Explorer

## Verified implementation snapshot (2026-12-18)

The repository now contains a provider-neutral transfer/copy core, MTP session and wire layers, MTP browsing and streamed upload/download providers, an append-only pending-upload journal, rooted POSIX filesystem operations, PS5 USB host adapter composition, runtime storage-root discovery, and an SDL2/DualSense GUI payload. Host CI has previously passed 39/39 CTest targets; the PS5Dev SDK probe and full PS5 Payload SDK compile/link workflow have also passed on the original development branch. Those results establish compilation and fake-transport behavior only, not physical-console compatibility.

Current safety work includes moving MTP upload-size validation ahead of remote object creation and retaining a created object handle when the data phase fails. Persistent recovery still has unresolved crash windows and journal-write-failure cases. The next acceptance gate is a passing host suite on the fix branch, followed by repeatable PS5 SDK builds and physical-console tests for USB discovery, MTP sessions, storage roots, both transfer directions, reconnect, and shutdown.


A PS5 homebrew file manager and bidirectional file-transfer project for browsing an Android phone over USB MTP.

## Upload recovery update (2026-12-18)

The fix branch writes a synced version-2 pre-creation intent before `SendObjectInfo`, then appends a version-1 pending-handle record after a valid handle is returned. It now also treats every non-cleared record recovered by a new provider as manual review and discards its stored handle; this prevents stale or reused MTP handles from being sent to `DeleteObject`, including after a successful upload whose cleared marker failed. A durable manual-review marker is written before an in-session cleanup attempt; if it cannot be synced, deletion is not attempted. User acknowledgement only clears the recovery metadata and never deletes a remote object. Host tests cover journal marker parsing and recovered-handle non-reuse. Fault injection and physical-console validation remain outstanding.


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
- TransferManager synchronizes active-task publication, cancellation, and final task cleanup so a concurrent cancel cannot mistake a just-starting job for a pending one or race task removal. The executor runs outside the lock; cancellation remains responsive through an atomic task-state transition.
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
- Incomplete MTP uploads may use their live remote object handle only in the current synchronized session. Handles restored from the journal are discarded because MTP may reuse them after reconnect. The provider requires manual destination review and blocks further uploads until acknowledged.
- Provider-level fake-transport coverage exercises SendObjectInfo/SendObject, transmitted payload, invalid-path and oversized-file rejection, deferred progress, and same-device cleanup confirmation.
- A composite provider namespaces Android and PS5 roots, allowing one browser and copy service to work across both providers.
- A PS5 storage registry probes `/data`, `/mnt/ext0`, `/mnt/ext1`, and `/mnt/usb0` through `/mnt/usb7` at runtime. It exposes only openable directories and marks a root writable only when access checks and a no-overwrite hard-link probe succeed.
- An SDL2 PS5 GUI is built against a pinned PS5 SDL fork. It supports DualSense navigation, Android MTP and PS5 root browsing, and single-file cross-root copy with rename-on-conflict, byte progress, and Circle cancellation.
- Before exit, the GUI may perform best-effort cleanup only while the original live session and handle remain valid; after a reconnect it discards the handle and leaves the item for manual review.
- Reconnect recovery is covered in the host fake transport: a simulated write failure after SendObjectInfo leaves a durable pending record; after provider recreation the stored handle is discarded, no DeleteObject is sent, and manual review acknowledgement is required before new uploads.
- Storage access capability values 0 (read/write) and 2 (read/write-delete) are treated as writable; value 1 remains read-only.
- Failed SendObject responses may trigger a same-session DeleteObject cleanup only after a durable manual-review marker is synced. If the connection is lost or the provider is recreated, the handle is never retried; manual destination review is required.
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
- MTP SendObjectInfo/SendObject is not an atomic remote publish. Durable pre-creation intent and pending records now fail closed, and stale handles are never reused after reconnect; automated on-device reconciliation and journal fault injection remain future hardening.
- Verify that the PS5 runtime provides a writable temporary-file location for the upload spool; host tests cannot prove this on-console behavior.
- Verify the existing PS5 USB FS ioctl adapter on-console: USB device-node discovery, interface claim/release, bulk endpoint reads/writes, timeout behavior, and reconnect handling.
- The inspected PS5SDK `include/sys/fcntl.h` declares `openat` when BSD or POSIX.1-2008 visibility is enabled, while `O_NOFOLLOW` and `O_DIRECTORY` are guarded by `__BSD_VISIBLE`. Added an opt-in `ps5_sdk_posix_probe` target (`-DMTP_EXPLORER_BUILD_PS5_POSIX_PROBE=ON`) that checks those flags and forces link references to `openat`, `dup`, and `close`; it must be built with the actual PS5 SDK toolchain. Header inspection alone is not a successful compatibility test. Runtime behavior still requires target verification.
- Run the optional POSIX probe with the actual PS5 SDK toolchain; resolve feature-visibility or missing-symbol failures before enabling the rooted helper in a console build.
- Verify the existing PS5 storage registry's candidate mount paths and trusted root-FD acquisition on the actual console; path presence and write permissions remain runtime-dependent.
- Verify internal/external storage visibility and write permissions on the actual console.
- Validate the queue-enabled GUI on the physical console: the FIFO queue, progress, speed, ETA, and cancellation compile, but controller polling and real transfer behavior remain unverified on-device.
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


## PS5 GUI transfer queue integration (initial milestone; superseded)

The initial queue integration used a flat batch of direct child files. That behavior was superseded by the recursive directory-copy milestone below. Do not use the original flat-copy description as the current implementation.

The current implementation and its limits are documented in **Recursive directory-copy milestone**: nested and empty directories are preserved, traversal is bounded to 32 levels and 4,096 entries, and at most 256 file jobs are planned. Jobs remain sequential on the GUI thread, with progress, speed, ETA, pending destinations, cancellation, and partial-result reporting.

The original queue-integration CI runs (#527, #380, and #67) validate that historical milestone only. Current verification is recorded in the latest-verification section of the recursive milestone. All CI checks remain build/host verification; physical-console behavior is a separate acceptance requirement.


## Recursive directory-copy milestone (implemented; physical validation pending)

The bounded recursive planner, sequential execution API, and PS5 GUI integration are implemented. The selected folder's contents are copied into the destination root; nested subdirectories and empty directories are preserved, and the selected folder is not added as an extra wrapper directory.

### Implementation

- `plan_directory_copy` performs iterative traversal with an explicit pending-directory vector and enforces configurable depth, entry, and file-job limits.
- Every provider entry path is checked against its parent/name pair. Unsafe names are skipped; malformed or repeated paths fail closed.
- Existing destination directories are reused. New directories are returned parent-first. A file-vs-directory collision fails preflight.
- File conflicts are preflighted with a non-overwriting Rename policy. Planned destination names are reserved across the tree.
- Unsupported, unreadable, and unknown-size files are skipped with reasons.
- `execute_directory_copy_plan` creates planned directories before streaming files through the existing bounded-memory copy service. It reports completed files, created directories, failed path, and partial completion. Completed work is not rolled back.
- The PS5 GUI routes selected folders through the recursive planner. Current limits are 32 levels, 4,096 entries, and 256 file jobs.
- A shared `make_directory_copy_task_context` maps planner output to TransferManager task context; both the core executor and GUI use it, preserving the original source path while applying the planned destination basename. It rejects mismatched source metadata, unsafe destination paths, and read-only destinations.
- GUI jobs execute serially through the FIFO TransferManager. The progress screen shows the active job, byte progress, average speed, remaining bytes, ETA, and pending destinations. Holding Circle cancels the active transfer and remaining pending jobs.
- The GUI now reports how many files and destination directories were already created when a copy is cancelled or fails, making partial results visible rather than implying rollback.
- The queue remains synchronous on the GUI thread: browsing and adding more jobs are unavailable until the batch finishes.

### Test coverage

- `transfer_manager_test`: active cancellation requested from another thread while the executor is blocked; verifies the manager returns Cancelled even when the executor later returns success.
- `directory_copy_planner_test`: nested paths, empty folders, existing destination directories, conflict renaming, unsupported/unreadable entries, traversal-like names, and configured limits.
- `directory_copy_execution_test`: nested payload bytes, empty-directory preservation, rename-on-conflict without overwriting, failure after one successful file, partial-result reporting, and cancellation during a large file transfer with temporary-writer abort.
- `mtp_wire_file_system_provider_test`: rejects mismatched SendObjectInfo storage/parent/object response tuples before file payload transmission; verifies MTP folder creation uses Association format with Generic Folder association; verifies existing folders are reused, file-name conflicts are rejected, and malformed folder response tuples fail closed.
- Existing MTP wire-session tests cover cancellation at the end of a payload and mid-stream cancellation behavior. Existing POSIX and composite-provider tests cover rooted directory creation, symlink/path safety, and provider forwarding.

### Latest verification

- Host Tests run #599 passed configure, build, and the complete host test suite after adding concurrent active-cancellation coverage: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50363345702
- PS5 SDK POSIX and MTP probes run #452 passed compile/link, ELF verification, and artifact upload: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50363345694
- PS5 Payload SDK Full C++ Core Build run #99 passed compilation/linking of every core translation unit and GUI, ELF verification, and uploaded both payload artifacts: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50363345797
- Host Tests run #584 passed all 38 CTest targets, including MTP folder reuse/conflict/malformed-response cases: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50359360499
- PS5 SDK POSIX and MTP probes run #437 passed: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50359360607
- PS5 Payload SDK Full C++ Core Build run #92 passed full C++ core/GUI compilation and linking, ELF verification, and uploaded both payload artifacts (`ps5-mtp-diagnostic-payload` and `ps5-mtp-explorer-gui`): https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50358811767

### Remaining acceptance work

- Physical-console verification with a real Android phone: USB device discovery, interface claim/release, bulk endpoints, MTP session, storage listing, and clean reconnect/shutdown.
- Exercise Android-to-PS5 and PS5-to-Android copies, including nested/empty folders, existing destination conflicts, non-ASCII filenames, zero-byte and large files, and destination-full behavior.
- Verify cancellation during directory creation and during active MTP/POSIX file transfers, then confirm the UI's partial-result counts.
- Verify internal/external mount visibility, write permissions, free-space behavior, and temporary spool capacity on the actual console.
- Verify DualSense button mappings, rendering, and progress-screen input polling on-device.
- Run the diagnostic and GUI payloads on the user's console and record actual firmware/runtime observations. CI compilation does not establish firmware 13.60 compatibility.
- MTP remote upload is not an atomic publish. A durable upload-recovery journal is now implemented on the PS5 GUI path; its remaining limits and physical acceptance checks are documented in **Persistent upload recovery journal** below.

Do not mark the project release-ready until the physical-console acceptance checks pass. Keep all work on the feature branch until the user explicitly approves merging or publishing.


## Persistent upload recovery journal (implemented; physical validation pending)

### Implementation

- Added `PendingUploadJournal`, an append-only, versioned journal rooted at an already-open trusted directory descriptor. The PS5 GUI selects the discovered writable `/data` root from the existing storage-root registry; it does not construct a guessed filesystem path.
- Records contain a monotonic sequence, state, MTP storage ID, object handle, and device serial. Each record has an FNV-1a checksum for accidental corruption detection. Journal input is bounded to 1 MiB and serial fields to 256 bytes.
- Appends use `openat` with `O_NOFOLLOW`, `O_APPEND`, and restrictive creation permissions; the file is synchronized with `fsync`, and the containing directory is synchronized when the journal file is first created. Records are never rewritten or removed. Truncated or invalid records fail closed.
- After a valid `SendObjectInfo` response, the provider persists the pending object handle before sending the object payload. If persistence fails, it attempts to delete the remote placeholder and does not proceed with the payload.
- A successful payload transfer or confirmed remote cleanup appends a cleared-state record. If the cleared marker cannot be persisted, the provider retains a manual-review state rather than automatically deleting the object after reconnect.
- Journal records restored by a newly created provider, and live handles invalidated by transport reconnect, always require manual destination review. Cross acknowledges the review without sending DeleteObject; Circle defers acknowledgement and keeps new uploads blocked.
- If no writable durable `/data` root is available, the PS5 GUI disables phone-to-PS5 uploads rather than silently falling back to volatile recovery state.

### Test coverage

- `pending_upload_journal_test`: journal load across object recreation, sequence advancement, cleared-state append, and fail-closed handling of a truncated/corrupt tail.
- `mtp_wire_file_system_provider_test`: a successful upload writes a pending record then a cleared marker; an interrupted upload retains its storage ID, object handle, and serial; confirmed cleanup appends a cleared marker; a newly created provider restores a pending record, preserves manual confirmation across identity-cache reset, and sends no `DeleteObject` automatically.
- The provider tests cover reconnect invalidation and stale-handle non-reuse; serial identity is not treated as proof that a pre-reconnect object handle remains valid.

### Known limitations

- There is an unavoidable narrow crash window between the device successfully creating an object in `SendObjectInfo` and the journal append completing. A crash in that interval can leave a remote placeholder without a persisted handle. Closing that gap requires a durable pre-creation intent record plus a safe, user-reviewed reconciliation strategy for objects whose handle was never received.
- A journal append failure after remote creation triggers best-effort deletion. If deletion also fails, recovery depends on whether the record reached durable storage; the UI reports manual cleanup instead of claiming recovery is guaranteed.
- The journal is append-only and capped at 1 MiB. It fails closed when full; automatic compaction/rotation is not implemented yet.
- FNV-1a is an integrity check against accidental corruption, not a cryptographic authenticity mechanism.
- The actual PS5 filesystem's `fsync` behavior, power-loss durability, and USB reconnect behavior have not been exercised on a physical console.

### Latest verification

- Host Tests run #623 passed all 39 CTest targets, including actual MTP upload-to-journal transitions, interrupted-upload retention, cleanup markers, provider recreation, and fail-closed corruption handling: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50368361206
- PS5 SDK POSIX and MTP probes run #476 passed: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50368361229
- PS5 Payload SDK Full C++ Core Build run #113 passed the complete core and interactive GUI compile/link plus ELF verification and artifact upload: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50367951838

### Remaining acceptance work

- On a physical PS5, verify the discovered `/data` root is writable and that file and directory `fsync` calls succeed.
- Simulate payload termination after the journal append, during object streaming, and after remote completion but before the cleared marker; reconnect and verify that persisted records always require review.
- Test same-device and different-device reconnects, corrupted/truncated journal files, journal-full behavior, and failed remote deletion.
- Exercise the narrow post-`SendObjectInfo`/pre-journal crash window and implement a user-reviewed intent reconciliation flow before claiming complete crash recovery.
- Keep the existing physical-console acceptance checks above: USB discovery, MTP sessions, bidirectional transfers, cancellation, storage permissions, DualSense mappings, and firmware compatibility.

Do not mark the project release-ready until physical-console acceptance and the remaining crash-window work pass. Keep all work on the feature branch until the user explicitly approves merging or publishing.
