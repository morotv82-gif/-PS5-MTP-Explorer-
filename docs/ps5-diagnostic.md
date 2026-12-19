# PS5 MTP diagnostic payload

## Purpose

`ps5_mtp_diagnostic_payload.elf` is a one-shot, read-only hardware diagnostic. It is not the finished file manager.

When launched as a PS5 ELF payload, it:

1. Scans the bounded `/dev/ugen` range configured in the entrypoint.
2. Opens the first compatible USB MTP interface without switching USB configurations or detaching an active driver.
3. Opens an MTP session and prints the USB VID:PID, device class tuple, active configuration, interface claim-ioctl result, bulk endpoint addresses, and endpoint maximum packet sizes.
4. Enumerates storage roots and prints their names and write-capability flags.
5. Opens each storage root and prints at most the first 16 entries.
6. Closes the MTP session and releases the USB interface.

It does not upload, download, delete, rename, or modify files on the Android device.

**Important interface-ownership caveat:** `claim_ioctl=ioctl-success` means only that `USB_CLAIM_INTERFACE` returned success. It is not proof of exclusive interface ownership. The pinned PS5 SDK exposes the FreeBSD USB ioctl ABI, and the corresponding upstream FreeBSD 9.0 `usb_generic.c` has `USB_CLAIM_INTERFACE` / `USB_RELEASE_INTERFACE` marked `TODO` in the generic ioctl handler ([source](https://github.com/freebsd/freebsd-src/blob/releng/9.0/sys/dev/usb/usb_generic.c)). The PS5 kernel may differ; only a physical-console test can establish its behavior. The diagnostic therefore reports the ioctl result rather than claiming that ownership was definitely acquired.

## Build artifact

The GitHub Actions workflow **PS5 Payload SDK Full C++ Core Build** creates an artifact named `ps5-mtp-diagnostic-payload`. The artifact contains the ELF file `ps5_mtp_diagnostic_payload.elf`.

The workflow uses the pinned PS5 Payload SDK v0.50 and links the complete core library plus the PS5 USB adapter sources. A successful CI build verifies compilation, linking, and ELF format only; it does not prove that USB enumeration or MTP communication works on a physical console.

## Device test prerequisites

- A PS5 environment that can load compatible ELF payloads.
- An Android phone connected to a PS5 USB host port using a data-capable cable.
- MTP / File Transfer enabled on Android, with the phone unlocked.
- A way to view the payload's standard output or runtime logs.

## Interpreting results

- **USB/MTP connection failed:** the payload did not find or claim a compatible MTP interface in its configured scan range, or the USB host operation failed.
- **MTP session opened:** the USB bulk transport and MTP OpenSession exchange completed. The `claim_ioctl` field reports only the return status of the claim ioctl; it does not independently verify exclusive ownership. The printed VID:PID and endpoint details identify which interface was selected; they are diagnostic observations, not proof that every transfer size or operation is supported.
- **Storage roots listed:** GetStorageIDs and GetStorageInfo succeeded.
- **Root entries listed:** GetObjectHandles and the initial GetObjectInfo requests succeeded or were safely represented as unavailable metadata entries.
- **Diagnostic completed:** CloseSession and USB cleanup returned successfully.

If no device is found, do not change USB configuration or detach drivers blindly. Capture the exact errno and console environment first; the scan range and adapter behavior should be adjusted from observed device-node information.

## Current limitation

This diagnostic does not render a graphical interface, read controller input, or perform file transfers. Those remain separate milestones. The first physical-console run is still required before claiming runtime compatibility.
