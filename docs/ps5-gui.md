# Interactive PS5 MTP Explorer

## Current GUI scope

The `ps5_mtp_explorer_gui.elf` target is an SDL2-based, full-screen PS5 payload. It uses the pinned PS5 SDL fork at commit `ee4c47dc0d617b3bc8f35108f9956baf228a1322`, including its PS5 video and DualSense joystick backends.

The UI combines two providers:

- Android phone storage over USB MTP.
- PS5 directory roots discovered at runtime.

It supports browsing storage roots and directories, selecting files, and copying between roots through the provider-neutral `TransferManager` FIFO. A selected file creates a one-job queue. Selecting a directory invokes the bounded recursive directory-copy planner: nested and empty directories are preserved, existing destination directories are reused, and file conflicts are resolved with non-overwriting renamed names. The GUI currently caps a folder plan at 32 levels, 4,096 entries, and 256 file jobs. Jobs execute serially on the GUI thread; the progress screen renders the active job, average transfer rate, remaining bytes, estimated queue ETA, and pending destinations while polling Circle cancellation between I/O chunks. The UI remains occupied during a batch, but the progress screen continues to update and accept cancellation.

Phone-bound uploads stage the source through the C runtime's `tmpfile()`; the availability, writable location, and capacity of that temporary-file facility still require physical-console verification.

## DualSense controls

- D-pad Up / Down: move selection.
- Cross: open a root or directory; confirm a destination and start a copy.
- Circle: go back, cancel destination selection, or cancel an active copy by holding it.
- Square: start copying the selected file to another storage root.
- Options: refresh the current view or retry the Android MTP connection.

Keyboard fallback is available in the SDL backend: arrow keys, Enter, Escape, F5, and Space.

## PS5 storage discovery

The platform layer probes these candidate directory roots, exposing only paths that can actually be opened as directories:

- `/data`
- `/mnt/ext1`
- `/mnt/ext0`
- `/mnt/usb0` through `/mnt/usb7`

These are runtime candidates, not guaranteed mount points on every firmware or console configuration. The registry scans them once at startup; restart the payload after attaching or removing a storage device. No system or user-install directories are recursively exposed.

A root is marked writable only if access checks pass and a temporary hard-link probe confirms the no-overwrite publication primitive used by the POSIX writer. The probe creates hidden temporary files and removes them immediately. A crash during that short probe could leave a hidden `.mtp-probe-*` file. Roots without the required primitive are kept read-only rather than risking silent overwrite.

## Incomplete MTP upload safety

After SendObjectInfo succeeds, a failed or interrupted SendObject may leave an incomplete object on the phone. The provider may use the live object handle only within the current synchronized session. Before issuing DeleteObject it persists a manual-review marker; after reconnect or provider recreation it discards any recovered handle and requires manual destination inspection instead of retrying a potentially stale handle.

A transport reconnect invalidates every outstanding live object handle, even if the same device serial is later observed; MTP may reuse handle values. The provider therefore never retries DeleteObject with a handle across reconnect. The UI asks the user to inspect the destination and acknowledge the review:

- Cross: acknowledge the manual destination review; this clears recovery metadata only and sends no DeleteObject.
- Circle: defer review; new uploads remain blocked until the destination has been inspected and acknowledged.

A persistent append-only journal records a pre-creation intent before SendObjectInfo, including storage ID, parent handle, expected size, destination filename, and device serial. After SendObjectInfo returns a valid object handle, a version-1 pending-handle record is appended; the reader supports legacy pending/cleared records, manual-review markers, and version-2 intents. If the app restarts with any non-cleared record, the UI discards the stored object handle, blocks further phone writes, and requires manual destination inspection. Cross acknowledges that review without sending DeleteObject; the user removes a file only if they independently confirm it is partial. A durable manual-review marker is also written before any in-session cleanup DeleteObject attempt. If the journal is unavailable or corrupt, uploads requiring durable recovery are blocked. Further crash-window and journal-write fault injection is still required.

## Build and verification

The GitHub Actions workflow **PS5 Payload SDK Full C++ Core Build** builds the core, PS5 USB adapter, SDL2 backend, diagnostic ELF, and interactive GUI ELF with the pinned PS5 Payload SDK v0.50. It uploads separate artifacts:

- `ps5-mtp-diagnostic-payload`
- `ps5-mtp-explorer-gui`

A successful build verifies compile, link, and ELF structure only. It does not prove that the video driver, DualSense input, USB host adapter, mount discovery, or file transfers work on a physical PS5. On-console testing is still required before calling the GUI runtime-ready.


## Runtime capability line

At startup, the GUI now probes the C runtime temporary-file facility with a one-byte write/flush/rewind/read/close round trip. It also samples SDL video initialization, controller availability, MTP connection state, and the storage registry's discovered/writable root counts. A compact `RUNTIME` line is rendered above the browser panel and refreshed when controller or MTP state changes.

The two directional `READY` labels mean only that the basic local prerequisites are present:

- `PHONE>PS5 READY`: MTP is connected and at least one local root passed the writable-root probe.
- `PS5>PHONE READY`: MTP is connected, at least one local root exists, and the temporary-spool round trip succeeded.

These are not guarantees that a particular phone permits writes, that a mount has enough free space, or that a large temporary spool will fit. The transfer providers still validate each operation. The diagnostics do not read or identify the PS5 firmware version and must not be treated as proof of firmware 13.60 compatibility.


## Transfer queue behavior

- Press Square on a regular file to queue that file.
- Press Square on a directory to plan a bounded recursive copy (maximum depth 32, 4,096 entries, and 256 file jobs); nested and empty directories are preserved.
- Existing destination directories are reused; file conflicts receive unique renamed paths, never silent overwrites.
- Choose a writable destination root and press Cross to execute the FIFO.
- Each file streams with bounded memory. Destination directories are created before file jobs execute.
- The progress screen shows job index, current file, bytes, average bytes/second, remaining queued bytes, a rough queue ETA, and up to five pending destinations.
- Hold Circle to cancel the active operation. Pending jobs are marked cancelled when the active job is cancelled; partial completion counts are reported.
- Queue execution currently runs synchronously on the UI thread; the progress callback polls input and redraws, but users cannot browse or add more jobs until the batch ends.

The queue and GUI integration compile in the PS5 SDK build and are covered by the existing portable queue/manager tests. The folder-batch orchestration itself still needs on-console validation.

The active transfer screen also lists up to five next pending destination paths so the user can see what remains in the current batch. This is a sequential queue, not a parallel transfer engine.
