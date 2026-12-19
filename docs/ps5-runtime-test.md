# PS5 runtime diagnostic test

This procedure is for the diagnostic ELF built by the PS5 SDK workflow. It is not the finished file manager.

## Before running

1. Use a PS5 environment that can load homebrew ELF payloads.
2. Connect the Android phone to the PS5 with a known data-capable USB cable.
3. Unlock the phone and select its USB File Transfer / MTP mode if Android prompts for a USB mode.
4. Do not start a file transfer from another application while the diagnostic is running.

## Run

1. Download the [latest verified diagnostic ELF artifact (PS5 SDK run #78)](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50429055960/artifacts/17284938798).
2. Extract `ps5_mtp_explorer.elf` from the artifact ZIP.
3. Load the ELF with the PS5 payload/ELF loader.
4. Wait for the PS5 notification and capture the complete notification text.

## What the diagnostic checks

- Presence and basic access to `/dev/usbctl` and `/dev/usb`.
- Read-only mount-table discovery using `getmntinfo`, including mount point, filesystem type, and read/write access checks.
- UGEN device enumeration and host-mode device count.
- Readability of USB configuration descriptors.
- Presence of a Still Image/MTP interface with both bulk IN and bulk OUT endpoints.
- Whether the adapter can open both bulk endpoints without automatically detaching a kernel driver.
- Whether an MTP session can be opened and DeviceInfo, StorageIDs, and StorageInfo can be requested.
- Whether the root directory can be listed through ObjectHandles and ObjectInfo metadata.

The diagnostic does not read file contents, upload files, delete files, reset the USB device, or modify PS5 system paths. It does not automatically register or write to any discovered mount point. Root listing reads metadata only and is bounded by the core's 4,096-entry limit.

## Interpreting results

- **USB device nodes missing or inaccessible:** the candidate FreeBSD UGEN path is not available to this payload as expected. Do not change kernel security settings or permissions to force it.
- **Mount points:** use the listed mount paths and their read/write flags to identify likely internal/external storage roots. No mount is assumed writable merely because it appears in the list.
- **UGEN devices = 0:** the backend could not enumerate a connected USB device. Check the cable, phone USB mode, and whether the phone is connected directly.
- **MTP descriptor candidates = 0:** the connected device did not expose a matching Still Image/MTP interface with bulk endpoints.
- **Bulk endpoints opened = no:** endpoint setup failed. The adapter intentionally does not detach a kernel driver automatically.
- **MTP session = no:** USB endpoint setup may have succeeded, but MTP protocol communication did not. Preserve the full notification for diagnosis.
- **Root listing = no:** the MTP session reached some earlier stage but directory enumeration or object metadata parsing failed.

Do not proceed to file uploads based only on a successful build. A successful on-console metadata diagnostic is required first; file transfers need separate disposable-file tests.

## Report back

Provide the full notification text or a screenshot. Keep the phone connected in the same USB mode used during the test so the result can be reproduced.
