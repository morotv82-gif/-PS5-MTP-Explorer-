# MTP device simulator

## Purpose

`tests/mtp_device_simulator_test.cpp` provides a stateful host-side MTP peer
connected to the production `MtpWireSession`, `MtpWireBrowser`, and
`MtpWireFileSystemProvider` through the real `MtpWireTransport` callbacks.
It is intended to validate protocol sequencing and provider integration without
a phone or PS5.

## Covered protocol flow

- Open and close an MTP session.
- Enumerate storage IDs and parse storage information.
- Enumerate object handles and parse object metadata.
- Read an object through the production file-reader path.
- Upload a file through the production `AtomicFileWriter` path:
  - `SendObjectInfo` command, data phase, and three-parameter response.
  - `SendObject` command, data phase, and final response.
  - Verify the uploaded ObjectInfo filename, storage ID, parent, declared size,
    and exact payload bytes.
- Upload a zero-byte file and verify its empty data phase.
- Upload a deterministic 256 KiB file over multiple short transport writes and verify the declared size and every payload byte after the simulated device receives it.
- Download a deterministic 256 KiB object through the production streaming reader using bounded output buffers and short transport reads, then compare every byte.
- Force short transport writes and reads so container framing is exercised
  across multiple callback invocations.
- Inject a USB disconnect partway through the `SendObject` data phase:
  - Verify the wire session is poisoned and upload cleanup remains pending.
  - Reconnect with fresh bulk pipes and open a new MTP session.
  - Mark the previous transport generation's object handle as stale.
  - Require explicit cleanup review and verify that no `DeleteObject` is
    sent with the stale handle.
- Simulate a full application-process restart after a disconnected upload:
  - Persist the pending object record through the production journal.
  - Destroy the provider and journal objects without running cleanup.
  - Recreate the journal/provider against the same directory and reconnect.
  - Verify that the pending record is restored and requires user confirmation.
  - Confirm that retiring the stale record writes a durable cleared snapshot
    without issuing `DeleteObject` against the possibly reused handle.
- Inject a truncated recovery-journal record into a separate simulator/provider:
  - Verify root enumeration reports a clear `ProtocolError` before issuing MTP
    storage-enumeration commands.
  - Verify upload-writer creation and cleanup retry are rejected while recovery
    state is unreadable.
  - Verify no `SendObjectInfo`, `SendObject`, or `DeleteObject` command is
    emitted and the corrupt journal bytes remain unchanged.
- The journal unit test additionally covers invalid record magic and checksum
  mismatch. It verifies that a new pending record cannot be appended over
  corrupt data and that failed recovery/append attempts preserve the file
  byte-for-byte. The existing torn-tail case remains covered.
- Journal storage-path hardening tests:
  - Reject a FIFO at the journal path without blocking on a reader/writer.
  - Reject a non-directory descriptor as the trusted journal root.
  - Preserve the existing symlink-target protection test.

## Important limits

This simulator is a protocol peer, not an Android MTP implementation or a USB
device emulator. It does not establish compatibility with a particular phone's
MTP descriptors, object-handle behavior, storage quirks, USB endpoint timing,
or PS5 USB FS kernel behavior. It does not replace physical testing of USB disconnect/reconnect, power loss,
cancellation, large transfers, or sustained throughput on the console. The
disconnect scenario validates the production session/provider recovery logic
against a simulated transport failure; it does not emulate electrical USB
detachment, PS5 kernel events, or Android firmware behavior.

The separate provider tests additionally cover interrupted uploads, poisoned
sessions, pending-upload journal recovery, and conservative cleanup after
reconnect. All of these remain host-side evidence, not proof of physical
hardware compatibility.
