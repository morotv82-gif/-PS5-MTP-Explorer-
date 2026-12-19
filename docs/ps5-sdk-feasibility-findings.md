# PS5 SDK feasibility findings

Reviewed PS5Dev/PS5SDK at commit `a2e03a2a0231a3a3397fa6cd087a01ca6d04f273`.

## Verified by CI

The isolated `ps5_sdk_posix_probe` target compiles and links with the pinned SDK toolchain and CRT. The resulting artifact is an ELF64 x86-64 FreeBSD-targeted static PIE. The probe checks feature visibility for `O_NOFOLLOW` and `O_DIRECTORY`, visibility of the POSIX `openat` declaration, and link resolution for the selected imports.

Latest workflow run: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50198526002

The corresponding host build and test suite also passed: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50198525847

The latest probe artifact is named `ps5-sdk-posix-probe-elf` (59,700 bytes; SHA-256 digest reported by GitHub Actions: `b1983e190a16433aee3e2195645344f6ef5695194ba254c7f65e66056f7e7a1e`).

This is a compile/link result only. The ELF has not been executed on a PS5, and the probe does not verify runtime behavior or the ABI of imported functions.

## POSIX import caveats

At the reviewed SDK revision, `ps5/libkernel.h` declares `_openat` through the SDK's generic import macro as a `uint64_t(void)` declaration. The latest probe avoids a function-pointer reinterpret cast and instead declares a private C-linkage symbol alias named `ps5_openat_import` with assembler symbol name `_openat` and the expected POSIX-shaped variadic signature. This proves that the linker resolves the symbol under that name; it does not prove that the runtime implementation has the expected argument handling, return semantics, or ABI.

The SDK CRT source declares wrappers for `close(int)` and `dup(int)`, and its resolver list includes `close`, `dup`, and the underscored `_openat` import. This is useful source-level evidence, but still not a target runtime test.

The production `src/core/posix_rooted_fs.cpp` continues to call the standard `::openat`, `::dup`, and `::close` interfaces. It has not yet been adapted or built as part of the PS5 SDK target. Do not change it until the SDK's wrapper mapping and runtime ABI are established.

## C++ and USB limitations

The SDK README says that the C++ standard library (STL) is not supported and that the SDK cannot currently build full proper applications. Its toolchain also explicitly adds `-nostdinc++`, so the project's STL-dependent C++ core cannot be assumed buildable with this toolchain. The current CI target intentionally builds only a small standalone probe, not the full C++ core.

The SDK tree contains FreeBSD-derived USB headers, including `libusb.h` and `dev/usb/usb_ioctl.h`, but the reviewed tree contains no libusb binary library (`.a` or `.so`). Header presence alone does not prove that libusb is implemented, that USB device nodes are exposed to payloads, or that the PS5 runtime permits userland access to USB devices.

## Next validation gates

1. Continue source-level investigation of the SDK CRT/import model and design a narrow PS5 POSIX compatibility layer only after the symbol mapping and ABI are supported by evidence.
2. Determine whether a supported C++ standard library/runtime exists for the intended PS5 payload environment. If not, evaluate a deliberately scoped alternative rather than attempting to compile the current STL-dependent core unchanged.
3. On an actual target, verify available USB device nodes, permissions, enumeration, descriptor reads, interface claiming, and bulk transfers before implementing the MTP USB adapter.
4. Keep PS4 USB APIs out of the PS5 backend unless PS5 symbols and ABI are independently verified.

No production USB backend, full PS5 application, or successful PS5 runtime execution is claimed by these findings.


## Latest CI verification (2026-12-18)

The current branch `ci/ps5-sdk-posix-link-probe` at commit
`c91f8079f49d4548d60f4a8a534803937d24a6fb` has two successful CI runs:

- PS5 SDK compile/link probes: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50199017247
- Host build and test suite: https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50199017352

The PS5 SDK workflow successfully built the pinned SDK CRT, configured the project probes, compiled and linked both probe targets, verified their output formats, and uploaded both ELF artifacts:

- `ps5-sdk-posix-probe-elf` — 59,700 bytes; SHA-256: `e0b1da2f3a8403a68ee07f7e3d995dece52db7e0de803f0bb4c9fc70fafaa2b5`.
- `ps5-sdk-mtp-container-probe-elf` — 60,649 bytes; SHA-256: `68803da12eb6f54c982fdf8b9d8111e93cfd81329b7ba4afa82ebecf0d4d6511`.

The MTP probe compiles and links the actual `src/core/mtp_container.cpp` implementation together with `tests/ps5_sdk_mtp_container_probe.cpp`. The codec header and implementation use C headers (`stddef.h` and `stdint.h`) and fixed-width/global integer types rather than C++ STL headers or containers. The probe exercises encoding and decoding of the real 12-byte MTP container header; it is not a second, copied implementation of the codec.

This result establishes compile/link compatibility for this isolated codec translation unit with the pinned PS5Dev SDK. It does not establish that the full MTP session/core builds, that the codec executes correctly on a PS5, or that any USB/MTP device access is available at runtime.

## Remaining MTP core STL boundary

A source-level review of the adjacent MTP units shows that the next protocol layers are not currently similarly isolated:

- `mtp_session.hpp/.cpp` use `std::vector` extensively; the session implementation also includes `<array>`.
- `mtp_device_info.hpp/.cpp` use `std::string` and `std::vector`.
- `mtp_storage_info.hpp/.cpp` use `std::string` and `std::vector`.
- `mtp_object_info.hpp/.cpp` use `std::string` and `std::vector`.
- `mtp_object_info_upload.hpp/.cpp` use `std::string` and/or `std::vector`.

These are not safe candidates for a mechanical header substitution: their public data models and parsing logic depend on dynamic containers and strings. The fixed-size container codec was a narrow, low-risk first extraction. Further work should identify stable wire-format primitives or design an explicit bounded-buffer API, with tests for capacity limits and malformed input, before attempting to replace the existing container-based APIs.

The POSIX `_openat` import caveat and USB runtime limitations described above remain unresolved. No production USB backend, complete PS5 application, or successful PS5 runtime execution is claimed.


## Candidate for the next no-STL extraction

Review of the current dataset parsers found repeated MTP UTF-16LE-to-UTF-8 string decoding logic in `mtp_object_info.cpp` and `mtp_storage_info.cpp`; `mtp_device_info.cpp` contains a separate reader with similar UTF-16 surrogate handling. The implementations already reject malformed surrogate pairs and require the MTP string terminator, but they build results in `std::string` and use dynamic containers.

A reasonable next isolated primitive is a bounded MTP dataset reader/string decoder with caller-owned output buffers and explicit capacity reporting. It should:
- accept a byte pointer, dataset size, and caller-maintained offset;
- decode little-endian scalar fields without unaligned integer loads;
- decode one MTP UTF-16LE string, including surrogate pairs, into a caller-owned UTF-8 buffer;
- report malformed input separately from insufficient output capacity;
- never allocate, own memory, or include C++ STL headers.

Before integrating it into the existing parsers, add host tests for empty strings, ASCII, multibyte BMP characters, valid supplementary-plane surrogate pairs, isolated high/low surrogates, missing terminators, truncated input, and insufficient output capacity. Then build the same implementation in a small PS5 SDK compile/link probe. Existing parsers should only be migrated after behavior-equivalence tests pass; their public `std::string`/`std::vector` APIs will remain STL-dependent unless separately redesigned.

This is a proposed next extraction, not an implemented feature or a claim of PS5 runtime support.


## Bounded MTP dataset reader: implementation and CI result (2026-12-18)

Added `include/mtp_explorer/mtp_dataset_reader.hpp` and
`src/core/mtp_dataset_reader.cpp`. This implementation uses only C headers,
fixed-width integer types, caller-owned buffers, and no C++ STL containers or
strings. It provides:

- little-endian readers for 16-, 32-, and 64-bit values;
- bounded decoding of an MTP UTF-16LE string into a caller-owned UTF-8 buffer;
- distinct results for invalid arguments, truncated input, invalid UTF-16, and
  insufficient output capacity;
- transactional failure behavior: on failure, the input offset and output size
  are unchanged and the output buffer is not modified.

The host test `mtp_dataset_reader_test` covers scalar reads, empty and
multibyte strings, a valid supplementary-plane surrogate pair, isolated
surrogates, embedded/missing terminators, truncated input, insufficient output
capacity, and unchanged state on failure.

The isolated PS5 SDK probe in
`tests/ps5_sdk_mtp_dataset_reader_probe.cpp` compiles and links the real reader
implementation and checks conversion of a supplementary-plane character.

CI evidence on commit `1938f5dd6098bb44371fa594ddfe81ef774610b2`:

- Host build and complete test suite succeeded:
  https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50199582539
- PS5Dev SDK CRT build, project configuration, all three probe compile/link
  targets, ELF format checks, and all artifact uploads succeeded:
  https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50199582430

The new artifact is `ps5-sdk-mtp-dataset-reader-probe-elf` (61,453 bytes;
SHA-256: `29ae74f0f8d25cb05ae30e36b82425e4926eabac414775e72b94d6d5dd74b8b2`).
It is a compile/link probe artifact, not a runtime test on a PS5.

At the time of the initial reader implementation, the three metadata
parsers still had separate string decoders. They have since been migrated to
use the shared bounded decoder internally. Their public models still use STL
containers and strings, so those parser translation units are not standalone
PS5 SDK targets; only the isolated dataset reader is currently proven
compatible with the pinned SDK toolchain.


## Shared MTP string decoder integration (2026-12-18)

The StorageInfo, ObjectInfo, and DeviceInfo parser implementations now call
`mtp_dataset_read_string_utf8` for their UTF-16LE-to-UTF-8 string conversion.
Their public structures and APIs are unchanged and still use `std::string` and
`std::vector`; only the duplicated string-decoding implementation was
consolidated. Each parser uses a bounded 1,021-byte stack buffer, sufficient
for the maximum one-byte MTP string code-unit count plus UTF-8 terminator, then
assigns the validated UTF-8 bytes into its existing string field.

The full host build and tests passed after this integration:
https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50199763545

The PS5 SDK workflow also passed after the parser integration, including the
three isolated probe builds and uploads:
https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50199763530

Artifacts from that run:

- `ps5-sdk-posix-probe-elf` — 59,700 bytes; SHA-256:
  `0b09fcb0fed1f5eaf0777faff458c4ccad3f3ad8857d674f748f1c89835da478`.
- `ps5-sdk-mtp-container-probe-elf` — 60,649 bytes; SHA-256:
  `83e3a490774082e71f225a966f5af3ae9c32813a81ed70c693def882232663e9`.
- `ps5-sdk-mtp-dataset-reader-probe-elf` — 61,453 bytes; SHA-256:
  `71098a47bfe721bf7aee8395f3010a1001b2497432735b5b4e108e82caee1acc`.

This does not make the three parser translation units PS5 SDK-compatible as a
whole: their models and collection handling still depend on C++ STL. The
no-STL guarantee applies to the standalone dataset reader implementation and
its dedicated probe only.

## Fixed-capacity MTP response decoder

A shared response decoder now lives in `include/mtp_explorer/mtp_response.hpp` and
`src/core/mtp_response.cpp`. It validates the MTP Response container type,
transaction ID, bounded container length, parameter alignment, and exact
parameter-byte count, then decodes up to five little-endian 32-bit response
parameters into a caller-owned fixed-capacity structure. It performs no
allocation and uses no C++ STL.

The session's command/response transaction path and data-out response path now
use this shared decoder rather than maintaining separate response-parameter
decoding loops. The GetObject completion and direct-error response paths also
use it for consistent validation. The host suite includes decoder boundary and
transactional-output tests, and the PS5 SDK workflow builds a standalone
`ps5_sdk_mtp_response_probe` ELF against the pinned SDK.

This remains a compile/link and host-test result only. It does not establish
runtime behavior on PS5 hardware, USB host-controller access, or end-to-end MTP
communication on the console.

## Fixed-capacity MTP command encoder

A fixed-capacity command encoder is now available in
`include/mtp_explorer/mtp_command.hpp` and `src/core/mtp_command.cpp`.
It serializes an MTP Command container and zero to five 32-bit parameters into
caller-owned storage, validates capacity and configured container limits, and
does not modify the destination buffer or output size on failure.

The main session command paths (generic transactions, GetObject,
SendObjectInfo, and SendObject) now use this shared encoder. Data-container
headers remain encoded through the existing container-header codec because
they are not Command containers. Host tests cover zero and maximum parameter
counts, little-endian serialization, invalid arguments, capacity limits, and
failure atomicity. A standalone PS5 SDK probe is included in the CI workflow.

This is still a host-test and SDK compile/link result, not a runtime test on
console hardware. The session as a whole continues to use STL and is not yet a
standalone target for the current PS5 SDK toolchain.


## MTP transport I/O extraction (2026-12-18)

The exact-length bulk transfer loops have been moved out of
`MtpSession` into the reusable `MtpTransportIO` component:

- `include/mtp_explorer/mtp_transport_io.hpp`
- `src/core/mtp_transport_io.cpp`

The component owns a copy of the callback-based `MtpTransport` descriptor and
provides `read_all` and `write_all`. It supports short successful transfers
by repeatedly invoking the callback until the requested byte count is complete.
It rejects null buffers for non-zero requests, missing callbacks, zero progress,
and callback-reported progress larger than the remaining request. Callback
errors are propagated without being rewritten. Zero-length operations succeed
without requiring a callback.

`MtpSession` now delegates its existing private transfer methods to this
component; protocol sequencing and session poisoning policy remain in the
session. The host test `mtp_transport_io_test` directly exercises partial
reads/writes, zero-length requests, invalid buffers, missing callbacks,
zero/oversized progress, and propagated timeout errors. The existing session
transport contract tests remain registered separately.

Host CI evidence on commit
`bf86e5c5ab270a2455195e857db812b964e8c855`:

- Host build succeeded.
- All 26 configured tests passed:
  https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50201620397

The transport component currently includes `MtpTransport` and `Status`, and
`Status` owns a `std::string`. Therefore this extraction is modular and
independently host-testable, but it is not a no-STL PS5 SDK probe. The SDK
workflow remains separate and does not compile this transport component or the
full `MtpSession`. No PS5 hardware, USB runtime, or end-to-end MTP test is
claimed.


## MTP disconnect handling and unified response reads (2026-12-18)

The data-out response reader used by SendObjectInfo and SendObject now uses
`MtpTransportIO::read_all`, matching the exact-read behavior used by the
session's other protocol paths. This removes a second implementation of the
partial-read loop and centralizes zero-progress, oversized-progress, and
callback error handling.

`MtpSession::notify_transport_lost()` is now available to the platform
adapter. It marks the session closed and permanently poisoned when the adapter
detects physical detach or replacement of the underlying transport. A new
session object is required after reconnect; the old transaction ID and protocol
state are never resumed.

The open-state guard now checks `poisoned_` before returning success for an
already-open session. This prevents a disconnected/desynchronized session from
being treated as healthy merely because its previous open flag remained set.

The host session test covers:
- transport read failure during a data-in operation;
- refusal to send later commands on the poisoned session;
- refusal to reopen a poisoned session;
- explicit transport-loss notification;
- no stale CloseSession command after physical detach.

Host CI on commit
`b326b316c05fb3ca737bafc6d5f5f472a4f4bfe9` succeeded, with all 26 tests
passing:
https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50201962739

The PS5 SDK workflow is not evidence for this STL-dependent session code; it
only builds the previously isolated POSIX and MTP codec probes. No physical
PS5 disconnect/reconnect or USB runtime test has been performed.


## Provider-neutral transfer execution manager (2026-12-18)

Added `TransferManager` as the execution layer above the existing
`TransferCoordinator`. It accepts queued operation callbacks, executes one
operation at a time, forwards byte progress into the queue and rate/ETA meter,
and resolves each job as Completed, Failed, or Cancelled. The operation callback
can directly adapt existing MTP upload/download functions by forwarding the
provided progress and cancellation callbacks.

Cancellation semantics are deliberately split:
- Pending jobs are removed from the runnable queue immediately.
- Active cancellation is an atomic request; the operation remains active until
  its executor observes cancellation and unwinds. This avoids releasing the
  queue's active slot while an MTP data phase is still in flight.
- A successful executor must report the full declared byte count before the
  manager marks the job Completed. An early success is converted to Failed.

The manager runs operations synchronously and serially. Enqueue, execution,
pending cancellation, and queue inspection belong to one owner thread; only
active cancellation requests are safe to issue concurrently. Platform
executors must poll the supplied cancellation callback between I/O chunks.
Operation contexts must outlive their queued task.

A host test suite was added for success, partial progress followed by failure,
active cancellation, pending cancellation, and zero-byte transfers. This layer
is provider-neutral and host-tested; it does not prove a PS5 USB host backend or
physical PS5 MTP operation.


The transfer manager is now connected to the real MTP file-transfer entry points
through `execute_mtp_upload_task` and `execute_mtp_download_task`. Platform
code can enqueue these adapters directly, preserving the existing streaming,
atomic-download, and cancellation behavior while receiving queue-level
progress and completion state. The upload adapter has an integration test
that exercises the manager, session, fake transport, and streamed file reader
together; this remains a host-side simulation, not a physical USB test.

The integration suite now exercises both directions through `TransferManager`:
upload uses the real MTP upload adapter and verifies the returned object handle;
download uses the real MTP download adapter and verifies the atomic writer commits
the expected bytes. Both are host fake-transport integration tests.


## Transfer queue presentation model (2026-12-18)

TransferQueueView now supports a manager-backed mode in addition to its
existing queue-only controller mode. Its snapshot() returns value-owned rows
for UI rendering, including the destination filename, source and destination,
state, byte counts, percentage, error text, active/selected flags, and the
active transfer's average speed and ETA when available. The snapshot does not
expose pointers into the queue, so a renderer can consume a stable copy for one
frame/update cycle.

Manager-backed cancellation delegates to TransferManager, preserving its
active-transfer cancellation request semantics. Since TransferManager::run_next
is synchronous, the view deliberately refuses to start a manager-backed transfer
through the generic UI StartNext dispatch action. The platform controller must
invoke TransferQueueView::run_next from a worker thread, not the rendering or
input thread. The queue-only legacy mode retains its original StartNext
behavior.

The expanded host test covers snapshot content, filename extraction from a
destination path, pending and completed states, progress percentage, manager
cancellation, and the guard against accidentally running synchronous I/O on the
UI dispatch path. This remains a presentation model; no specific console UI
framework or physical PS5 runtime is claimed.


Thread ownership note: the manager-backed view and its snapshot/dispatch methods
must be used on the same owner worker thread as TransferManager operations. The
returned TransferQueueRow vector is value-owned and can be handed to the UI/render
thread after it has been created. Do not read or mutate the live manager queue from
the UI thread while the worker is executing; UI input should be posted to the owner
thread, which performs dispatch and publishes a fresh snapshot.


## PS5 SDK USB host interface reconnaissance (2026-12-18)

Inspection of the pinned PS5Dev/PS5SDK revision a2e03a2a0231a3a3397fa6cd087a01ca6d04f273 found two relevant header surfaces:

- include/libusb.h declares the familiar libusb API surface, including device enumeration, descriptors, interface claim/release, and synchronous bulk transfers. However, the pinned SDK checkout does not provide a corresponding libusb implementation/library artifact that the project can link against. Header declarations alone are not an available runtime.
- include/dev/usb/usb_ioctl.h exposes FreeBSD-style USB controller and generic-device ioctl definitions, including USB_DISCOVER, USB_DEVICEINFO, USB_CLAIM_INTERFACE, USB_FS_INIT/OPEN/START/COMPLETE, and the generic-device name ugen. These declarations suggest a possible direct ioctl-based backend, but do not establish that the corresponding device nodes, permissions, kernel interfaces, or host-controller behavior are enabled on PS5.

Added tests/ps5_sdk_usb_ioctl_probe.cpp and a dedicated SDK build target. The probe includes the SDK USB ioctl header and compiles/links representative ioctl constants and ABI structures against the pinned PS5 CRT without STL. It is intentionally a compile/link compatibility probe only: it does not open a USB device, issue an ioctl, enumerate a peripheral, or perform bulk I/O. Passing this probe must not be described as runtime USB support.

The next implementation decision is to build a small, isolated raw-USB adapter behind the existing MtpTransport callbacks only after the SDK probe passes. That adapter should make device-node discovery, descriptor parsing, interface claim, endpoint open, short-transfer handling, detach detection, and cleanup explicit, with all device-specific assumptions verified on actual PS5 hardware before enabling file transfers by default.


## USB MTP descriptor discovery groundwork (2026-12-18)

Added a platform-independent parser for raw USB configuration descriptors. It identifies a PTP/MTP Still Image interface (class 0x06, subclass 0x01, protocol 0x01), selects a complete interface with one bulk IN and one bulk OUT endpoint, and reports configuration value, interface number, alternate setting, endpoint addresses, and maximum packet sizes. It rejects truncated descriptors, inconsistent total lengths, invalid descriptor lengths, duplicate bulk directions, and zero-sized bulk packets. Host tests exercise valid selection and malformed/non-MTP configurations.

The parser is deliberately separate from USB device I/O. It does not enumerate devices, claim an interface, open endpoints, or prove the PS5 kernel exposes a usable USB host device node. The pinned SDK USB ioctl probe now compiles and links as a PS5 payload ELF using the SDK's payload_main entry point; it validates header/ABI compile compatibility only. The workflow also retains the generated ELF as an artifact. This is not evidence of successful USB enumeration or data transfer at runtime.

Next USB backend work must keep kernel-facing operations behind an injected syscall/USB-host interface, so host tests can validate descriptor matching, error mapping, and transfer lifecycle without pretending a Linux host reproduces PS5 USB behavior. Runtime support remains conditional on actual device-node and ioctl validation on PS5.


## PS5 USB FS bulk endpoint adapter (experimental, 2026-12-18)

Added platform/ps5/ps5_usb_fs_bulk.{h,cpp}, a low-level adapter around the pinned SDK's USB_FS_INIT/OPEN/START/COMPLETE/STOP/CLOSE/UNINIT ioctls. It accepts an already-open device descriptor and already-claimed MTP interface, then configures two bulk pipes from the parsed IN/OUT endpoint addresses. It keeps endpoint ABI state per device, uses caller-owned transfer buffers, checks frame completion and actual lengths, enforces the SDK's USB_FS_MAX_BUFSIZE, and poisons the pipe pair after transfer/timeout errors. Destruction closes opened endpoint resources and uninitializes the USB FS layer; fd ownership and interface claim/release remain with the caller.

Added MtpUsbFsTransportContext as the provider-neutral bridge from platform bulk operations to the existing MtpTransport callbacks. It maps errno-style failures into MTP Status values, preserves short successful transfer counts for MtpTransportIO's exact-length loops, and rejects oversized completions. Host tests use injected fake bulk operations to validate short reads/writes, timeout/disconnect mapping, missing callbacks, and zero-progress handling.

The SDK-specific USB FS source is compiled and linked in the dedicated SDK probe, separately from the host-tested MTP bridge. It still does not implement device-node enumeration, opening `/dev/ugen*`, configuration selection, or interface claim/release. No runtime PS5 USB ioctl has been issued by CI, and no physical phone/device has been tested. In particular, endpoint ioctl behavior and poll/completion semantics must be verified on the target PS5 firmware before treating this adapter as production-ready.


## PS5 MTP device-node discovery and interface selection (experimental, 2026-12-18)

Added a bounded scanner for `/dev/ugen<bus>.<unit>` device nodes. The caller supplies the bus count and maximum unit number; the scanner opens candidates read/write and nonblocking, reads the USB device descriptor, checks the active configuration index with USB_GET_CONFIG, fetches only that configuration's full descriptor set, and runs the same STL-free MTP descriptor parser used by host tests. It does not switch configurations, reset devices, or detach an active kernel driver. Interfaces reported active by USB_IFACE_DRIVER_ACTIVE are skipped. It requests USB_CLAIM_INTERFACE only when the driver-active query reports no active driver (or that query is unavailable), then selects a nonzero alternate setting if required and initializes the two bulk pipes.

The descriptor parser now preserves both bInterfaceNumber and the zero-based interface ordinal. This distinction matters because FreeBSD USB ioctl APIs such as USB_SET_ALTINTERFACE address interfaces by ordinal, not necessarily by the descriptor's bInterfaceNumber. A host test covers an MTP interface whose descriptor number is 4 but whose ordinal is 1.

Important compatibility caveat: the pinned SDK headers are based on FreeBSD 9-era USB ioctl definitions. In upstream FreeBSD 9's usb_generic.c, USB_CLAIM_INTERFACE/USB_RELEASE_INTERFACE are present but marked TODO; PS5's kernel implementation may differ. Therefore the claim ioctl's behavior is not assumed to be functional merely because it compiles. The scanner never forcibly detaches a driver. Device-node naming/range, active-config semantics, interface claim behavior, and USB_FS endpoint operations all remain unverified on the actual PS5 runtime.


## Allocation-free MTP wire session (2026-12-18)

Added MtpWireSession as a no-STL transaction engine built on the already SDK-compiled container, command, and response codecs. It uses fixed stack buffers and caller-provided read/write callbacks; supports OpenSession/CloseSession, generic data-in transactions, streamed GetObject, SendObjectInfo-style data-out transactions, and streamed SendObject. Payloads move through bounded 16 KiB sink/source chunks; short successful USB transfers are completed by exact-I/O loops. It validates transaction IDs, container types and lengths, response parameter counts, source/sink progress, cancellation, and final response codes. Transport/protocol failures poison the session rather than attempting unsafe protocol resynchronization.

The host suite now includes a fake-wire integration test covering session open/close, data-in payload delivery, streamed object reads, streamed object writes, short transport progress, malformed transaction IDs, and zero-progress rejection. The same MtpWireSession source is included in the PS5 SDK USB probe, so the SDK workflow now checks that this MTP transaction layer compiles without C++ STL alongside the raw USB FS adapter and descriptor parser.

This creates a viable no-STL protocol path, but it is not yet a full replacement for the higher-level STL-based MtpSession, FileEntry, filesystem, transfer manager, or UI models. The PS5-side scanner and bulk adapter are still not validated against an actual PS5 USB device, and the complete application is not yet buildable as one PS5 payload.


## PS5 USB-to-MTP connection composition (2026-12-18)

Added a no-STL connection wrapper that composes the `/dev/ugen` scanner, bulk endpoint adapter, and MtpWireSession. A caller zero-initializes Ps5UsbMtpConnection, supplies a bounded bus/unit scan range and transfer buffer size, and the wrapper opens the first matching MTP device, creates MtpWireTransport directly from ps5_usb_mtp_bulk_write/read callbacks, and issues OpenSession. Close attempts CloseSession only while the session is synchronized, then releases endpoint resources, the interface reservation if supported, and the file descriptor. A detach notification permanently invalidates the wire session and tears down the USB device. The wrapper never resets the USB device or forcibly detaches a kernel driver.

The complete low-level chain (raw descriptor parser, device scanner, USB FS bulk adapter, and allocation-free MTP session) is now compiled together in the dedicated PS5 SDK probe with C++ exceptions and RTTI disabled, matching the SDK's lack of those runtime facilities. This is still compile/link validation: the scan path, interface-active/claim ioctls, endpoint completion behavior, and MTP OpenSession have not been executed on a physical PS5.


## Allocation-free MTP storage and object browsing (2026-12-18)

Added `MtpWireBrowse` in `include/mtp_explorer/mtp_wire_browse.hpp` and
`src/core/mtp_wire_browse.cpp`. This is a no-STL layer over the allocation-free
wire session and bounded dataset reader. It parses StorageIDs and ObjectHandles
into caller-provided arrays, and decodes StorageInfo and ObjectInfo into fixed
capacity structures with UTF-8 filename, date, description, and volume fields.

The wire wrappers now issue the MTP GetStorageIDs (0x1004), GetStorageInfo
(0x1005), GetObjectHandles (0x1007), and GetObjectInfo (0x1008) operations,
validate the final OK response, and pass data through caller-owned bounded
buffers. Object handle queries use the standard three parameters: storage ID, object
format code, and association/parent object handle. The API uses no heap allocation and is included in
the PS5 SDK compile/link probe.

Host tests cover storage-ID and object-handle arrays, capacity failures,
StorageInfo numeric fields, ObjectInfo fields, and malformed/truncated input.
The host and SDK workflows are required to pass before this layer is treated
as integrated. The browsing API is currently a bounded first step: individual
datasets larger than the supplied buffer are rejected, and this is not yet a
complete paginated UI/browser. No physical PS5 USB or MTP runtime test is
claimed.


## Allocation-free MTP browser model (2026-12-18)

Added `MtpWireBrowser` in `include/mtp_explorer/mtp_wire_browser.hpp` and
`src/core/mtp_wire_browser.cpp`. The caller owns all storage-ID, object-handle,
and dataset scratch buffers. The model discovers storages, reads storage
metadata, opens a storage root, enters a generic-folder association, returns
to the parent, and loads a caller-selected local page of object metadata.
Directory entries are recognized by Association format (0x3001) and Generic
Folder association type (0x0001). Root parent is the standard 0xffffffff
handle. The model fetches ObjectInfo only for the requested page, rather than
eagerly querying every object.

Added `mtp_wire_get_object_handles_into` so callers can supply the dataset
buffer size instead of being limited to the original fixed 16 KiB scratch
array. Browse parser failures now distinguish caller output capacity
(`OutputTooSmall`) from malformed datasets (`MalformedDataset`). This does
not create protocol-level pagination: GetObjectHandles still returns the
complete child-handle dataset, which must fit the caller's bounded buffer and
handle array. The page size is a local presentation choice.

Host fake-wire integration tests cover storage discovery, opening a storage,
two-item page materialization (folder and file), entering a folder, and
returning to root. Latest host suite passed 32/32 tests. The PS5 SDK probe
also compiled and linked the no-STL browser model. This remains compile/link
and simulated-transport evidence only; physical PS5 USB/MTP runtime behavior
has not been tested.


## Existing browser-model integration

Added the host-side STL adapter `MtpWireFileSystemProvider` in
`include/mtp_explorer/mtp_wire_file_system_provider.hpp` and
`src/core/mtp_wire_file_system_provider.cpp`. It implements the existing
`FileSystemProvider` contract for storage enumeration and directory listing,
allowing the established `FileBrowserModel` and controller-neutral browser
actions to consume the new low-level MTP browser. Storage IDs are exposed as
opaque decimal strings; object handles remain opaque object IDs. Folder path
segments are resolved by enumerating the current folder and entering matching
association objects. Returned entries are converted to the provider-neutral
`FileEntry` representation and remain sorted by the existing browser model.

The adapter currently implements browsing only. Its `open_read` and
`create_atomic_writer` methods explicitly return NotImplemented; transfer
streaming still uses the existing MTP transfer/session path and is not silently
claimed as integrated with this wire-provider bridge. The adapter is a host
STL layer and is not included in the no-STL PS5 SDK probe. A fake-wire test
covers storage enumeration, root listing, folder navigation, and parent return
through the actual `FileBrowserModel`.


## Host FileBrowserModel provider bridge validation (2026-12-18)

The STL-side `MtpWireFileSystemProvider` now bridges the low-level
`MtpWireBrowser` into the existing `FileSystemProvider` contract. This lets
the existing `FileBrowserModel` enumerate MTP storage roots, list a directory,
navigate into a folder, and return to its parent. Folder path lookup uses
single-entry metadata reads to stop as soon as the requested folder is found.
The adapter reports storage writability from MTP StorageInfo access capability.

The fake-wire integration test exercises the actual FileBrowserModel through
this provider. Host CI passed 33/33 tests, and the separate PS5Dev SDK probe
successfully compiled and linked the allocation-free low-level browser
components. The STL provider adapter is intentionally excluded from the
no-STL SDK probe. Its `open_read` and `create_atomic_writer` operations
currently return NotImplemented, so this is browsing integration only, not
end-to-end file transfer integration. Physical PS5 runtime validation remains
outstanding.


## Pull-based MTP object reads and provider download path (2026-12-18)

Added `MtpWireObjectRead` and the begin/read/finish/abort API to
`mtp_wire_session.hpp/.cpp`. It reads GetObject payloads incrementally into
caller-provided buffers, validates the final transaction response, handles
short USB transfers through the exact-read loop, and poisons the session if
an active data phase is abandoned. A valid device rejection response is fully
consumed and does not poison the synchronized session.

The host-side `MtpWireFileSystemProvider::open_read` now resolves a relative
file path through the MTP browser and returns a `FileReader` backed by this
pull-based object reader. This enables the existing stream-copy service to
read MTP objects into a caller-provided destination writer without buffering
the entire file. The provider's `create_atomic_writer` remains
NotImplemented; MTP upload through this provider is not claimed. Existing
MTP upload tasks remain a separate integration path.

The provider integration test now exercises root enumeration, directory
navigation, opening a file, and passing the resulting FileReader through the
existing copy_stream service into a fake atomic destination. The fake USB
transport deliberately returns short reads, and the test verifies the exact
file bytes and successful destination commit. Host CI passed 33/33 tests;
the PS5Dev SDK compile/link probe also passed with the allocation-free
session reader included. These are simulated transport and compile/link
checks, not physical PS5 runtime validation.
