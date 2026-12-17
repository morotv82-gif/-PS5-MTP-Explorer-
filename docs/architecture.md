# Architecture (initial proposal)

## Design goal

Keep the file-browser experience independent from the unverified PS5 USB/MTP implementation. This allows UI and transfer-state logic to be developed without pretending that device communication already works.

## Proposed layers

1. **File manager UI**
   - Device and storage views
   - Directory listing, selection, and copy operations
   - Transfer queue, progress, speed, and error presentation

2. **Application services**
   - File-browser state
   - Transfer queue and cancellation
   - Conflict handling (skip / rename / replace only after explicit confirmation)

3. **Provider interfaces**
   - `DeviceProvider`: enumerate and describe connected devices
   - `MtpProvider`: open sessions and list/read Android MTP objects
   - `StorageProvider`: enumerate permitted PS5 destinations and perform file operations

4. **Platform implementation**
   - PS5 USB-host and MTP transport
   - PS5 filesystem/storage integration
   - Logging and diagnostics

## MTP direction

An Android phone commonly exposes MTP as a USB device and responds to MTP commands. The PS5 application must act as the USB host and MTP initiator. USB enumeration, interface discovery, MTP session setup, object enumeration, and data transfer are separate milestones.

## Current unknowns

- Which USB-host APIs and controller interfaces are usable from the selected PS5 homebrew environment?
- Whether the available SDK exposes the required interfaces directly or needs a separate implementation.
- Which PS5 storage APIs are safe and supported for homebrew.
- Which build toolchain and runtime are appropriate for the first executable prototype.

These are research questions, not implemented capabilities.

## Non-goals for the first prototype

- Installing or launching PKG files
- Modifying system security settings
- Deleting or moving source files
- Claiming support for untested firmware or jailbreak versions
