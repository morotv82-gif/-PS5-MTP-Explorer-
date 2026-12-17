# USB / MTP research notes

## Confirmed from the inspected SDK source

- The PS5 Payload SDK describes itself as an SDK for payloads targeting exploited PS5 systems.
- Its README documents a POSIX-oriented build flow using Clang/LLD and Make, with CMake listed among optional tools.
- The SDK README says its binary distribution is intended to work across architectures including `aarch64`.
- The inspected `include/ps5/kernel.h` declares kernel helper functions and an address symbol named `KERNEL_ADDRESS_BUS_DATA_DEVICES`.

## Not established

The inspected header does **not** declare a public USB host-controller API, USB device-enumeration API, USB bulk-transfer API, or MTP client. The bus-data-devices symbol alone does not establish any of those capabilities.

A code search in the SDK repository for USB host-controller / device-enumeration / libusb terms did not return matching source results. This is not proof that no lower-level route exists; it means the current evidence is insufficient to implement one safely.

## Required proof-of-concept milestones

1. Identify a documented or source-verifiable USB host interface usable by a PS5 homebrew process.
2. Enumerate a connected USB device without changing kernel security flags.
3. Read its USB descriptors and identify the MTP interface and endpoints.
4. Open an MTP session and request device/storage information.
5. List one directory and read one small test object.
6. Test disconnects and timeouts without crashing or corrupting storage.

## Android MTP protocol boundary

The Android phone is expected to act as the MTP responder. The PS5 side must provide the host-side transport and MTP initiator. These are separate layers: USB enumeration is not the same as MTP session support.

## Safety constraints

- Do not modify kernel security flags or credentials to make USB work.
- Do not write to undocumented internal PS5 paths.
- Keep initial storage tests non-destructive and use disposable test files.
- Mark hardware support as unverified until tested on the target console.
