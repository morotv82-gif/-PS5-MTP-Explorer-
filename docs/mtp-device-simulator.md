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
- Force short transport writes and reads so container framing is exercised
  across multiple callback invocations.

## Important limits

This simulator is a protocol peer, not an Android MTP implementation or a USB
device emulator. It does not establish compatibility with a particular phone's
MTP descriptors, object-handle behavior, storage quirks, USB endpoint timing,
or PS5 USB FS kernel behavior. It also does not replace physical testing of
disconnect/reconnect, power loss, cancellation, large transfers, or sustained
throughput on the console.

The separate provider tests cover interrupted uploads, poisoned sessions,
pending-upload journal recovery, and conservative cleanup after reconnect.
Those tests are still host-side tests and do not prove the same behavior on
physical hardware.
