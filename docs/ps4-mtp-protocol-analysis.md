# PS4 MTP protocol and transfer analysis

Reviewed upstream source: https://github.com/nueex/ps-mtp-explorer
Review date: 2026-12-18
Purpose: extract implementation requirements for this independent PS5 project. This document records source observations and design guidance; it does not claim that the PS5 USB runtime works.

## 1. MTP protocol implementation observed

Files inspected:
- `src/mtp.c` (blob `9ffa6afa045844dd7628971a4344e236a2c98b6c`)
- `include/psmtp/mtp.h` (blob `4198629cc6af3f6806c2b6ded7544197ab5e5540`)

The upstream client separates transport from MTP transactions. Its transport contract is a caller-owned context with read, write, and monotonic-clock callbacks. The MTP client does not own or close the USB handles. This is a strong architectural fit for our existing provider boundary.

### Container framing

The implementation uses the standard 12-byte MTP container header:
- 32-bit total container length, little-endian;
- 16-bit container type;
- 16-bit operation/response code;
- 32-bit transaction ID.

The inspected implementation distinguishes command (type 1), data (type 2), and response (type 3) containers. It checks minimum/maximum lengths, transaction-ID matching, operation-code matching, response-code shape, and parameter alignment. It also bounds container allocation and marks a client poisoned after malformed or incomplete transaction state, preventing unsafe reuse of a desynchronized stream.

### Device and session flow

The inspected source implements these operations:
- GetDeviceInfo: `0x1001`
- OpenSession: `0x1002`
- CloseSession: `0x1003`
- GetStorageIDs: `0x1004`
- GetStorageInfo: `0x1005`
- GetObjectHandles: `0x1007`
- GetObjectInfo: `0x1008`
- GetObject: `0x1009`

It parses device information and the device-advertised operation list before relying on optional operations. Session setup uses a transaction counter and has explicit recovery handling for a device that reports an already-open session. That recovery behavior is device-specific defensive logic and should be tested against actual Android devices before adopting it.

### Data parsing and defensive limits

The source decodes MTP strings from UTF-16LE into UTF-8, including surrogate-pair validation. It validates array lengths, object/storage record lengths, and trailing bytes. It defines caps for container size, item count, storage count, operation count, and string bytes.

For our implementation, preserve these general safeguards:
- validate all lengths before allocation or pointer arithmetic;
- reject malformed UTF-16 and invalid surrogate pairs;
- bound all protocol-controlled counts;
- validate transaction IDs and response types;
- treat timeout, disconnect, malformed response, and device rejection as distinct outcomes;
- do not retry a partially consumed MTP transaction unless the protocol/session is explicitly resynchronized.

## 2. USB interface discovery observed

Files inspected:
- `src/usb_select.c` (blob `c8702dd2d9cca584df93132dd68dc3b6e897093c`)
- `include/psmtp/usb_select.h` (blob `7fbacb285acc0702c66dfa14ab8682907d79555f`)

The source parses a USB configuration descriptor stream and validates descriptor lengths, interface counts, alternate settings, endpoint counts, and duplicate interface/alternate pairs.

Its interface preference is:
1. Standard Still Image Class interface (class 6, subclass 1, protocol 1).
2. Vendor-specific interface only when separately positively identified as MTP-compatible.

For a candidate interface it collects bulk IN and bulk OUT endpoints and an interrupt IN endpoint, rejects duplicate/invalid endpoint addresses and unsupported endpoint types, and refuses to guess if multiple distinct eligible interfaces remain. It also parses Microsoft OS descriptors used to positively identify compatible vendor interfaces.

Important distinction: this is descriptor-selection logic, not USB host access. It only becomes useful after a PS5 backend can reliably enumerate a connected device and read its descriptors. The exact endpoint requirements and vendor-interface behavior must be validated against Android phones; do not assume every MTP implementation exposes identical descriptors.

## 3. Copy and integrity behavior observed

File inspected:
- `src/copy.c` (blob `b41ca35d9c8548ab3674073a1fe84122da8a065e`)

The copy path is deliberately more than a read/write loop:
- it re-reads object metadata before copying and compares identity-relevant fields;
- it probes the device operation list and chooses supported object-read modes;
- it checks reported object size and large-file capability;
- it verifies available destination capacity where the sink can report it;
- it writes through a sink abstraction, handles partial writes, and rejects zero-progress writes;
- it computes SHA-256 and optionally CRC-64/XZ;
- it can perform post-copy verification and publishes only after the staged transfer has passed required checks;
- it checks cancellation/progress and logs byte counts without exposing file names.

This is a useful behavioral specification for later copy services. We should not port the whole copy subsystem before our local-storage provider is real and testable.

## 4. Transfer-rate measurement observed

File inspected:
- `src/transfer_meter.c` (blob `76b3164cdd31b3d51800781ec60f6855d41aa059`)

The meter estimates speed from a rolling time/byte sample window, waits for enough elapsed time before showing a rate, resets on phase/total changes or counter regressions, and suppresses stale speed after a no-progress interval. ETA is shown only when a positive, sufficiently stable rate is available.

Our transfer UI can implement this behavior independently using the existing transfer-job model; it does not depend on USB or MTP.

## 5. SHA-256 implementation and licensing scope

File inspected:
- `src/sha256.c` (blob `e22ec542efd24f4d71144ee57d2d5cf654421e43`)

The file identifies itself as an original SHA-256 implementation referencing FIPS 180-4 and has the upstream GPL-3.0-or-later header. The upstream `LICENSE_SCOPE.json` lists this file and the MTP/USB-selection/copy/transfer-meter files among fully original files, under the maintainer's stated grant. The upstream `LICENSING.md` separately warns that the complete repository/application is not cleared for redistribution due to unresolved inherited `libjbc` rights and third-party assets.

Therefore, this project will not copy source files in this pass. We can implement our own protocol core from the public MTP specification and use the inspected code as a design reference. If we later decide to reuse any GPL-covered source, preserve its copyright and license notices, document modifications, include the GPL terms, and ensure the combined distributed work complies with GPL. Do not import `libjbc`, PS4 platform code, fonts, branding, or uncleared assets.

## 6. Concrete next implementation sequence

1. Implement a platform-neutral MTP container codec and parser in our own source, with bounded inputs and unit tests.
2. Add MTP session/transaction state handling on top of the existing transport-neutral interfaces.
3. Add unit tests using synthetic byte streams for valid and malformed device/storage/object responses.
4. Separately prove PS5 USB enumeration and descriptor retrieval with a minimal diagnostic. No MTP code should claim device connectivity until this succeeds.
5. Connect the verified USB bulk endpoints to the transport callbacks, then test GetDeviceInfo and storage enumeration on a real Android phone.
6. Add directory listing and small-file download/upload tests before integrating recursive copy, hashing, UI, or archive support.

## 7. Explicit unknowns

This review does not establish:
- a linkable PS5 libusb/libusb20 implementation;
- a usable PS5 userland USB device-enumeration path or permissions;
- USB Host operation on the user's firmware 13.60 / etaHEN setup;
- that Android MTP works with the PS5 USB controller/backend;
- the PS5 UI framework or a deployable PS5 build.

These remain blockers, not solved features.
