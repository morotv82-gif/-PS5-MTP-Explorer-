# PS5 MTP Explorer — v0.1.0-rc.1 engineering release candidate

**Candidate date:** 2026-12-19  
**Source commit at candidate build:** `06ce3e3cc89401c93fc992e1706b7bd1b77b5eeb`  
**Build SDK:** PS5 Payload SDK v0.50 (pinned)  
**Status:** CI-verified build candidate; physical-console acceptance is still pending.

This document records the candidate build and its known limits. It is not a claim that the application is ready for general use.

## Candidate contents

1. `ps5_mtp_explorer_gui.elf` — interactive SDL2/DualSense file-browser and transfer payload.
2. `ps5_mtp_diagnostic_payload.elf` — one-shot, read-only USB/MTP diagnostic payload.

## Verified checks

- Host CI: 39 of 39 CTest tests passed.
- PS5 SDK POSIX/MTP probe workflow: successful; all six probe executables compiled, linked, format-checked, and uploaded.
- Full PS5 Payload SDK workflow: successful; complete core, USB adapter, diagnostic payload, and GUI payload compiled and linked.
- Both deliverable payloads passed the workflow's ELF64 and x86-64 header checks.
- USB VID/PID decoding was corrected to decode the SDK's two-byte descriptor fields as little-endian values.

### Build records

- Host tests: [workflow run 50415571173](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50415571173)
- SDK probes: [workflow run 50415571090](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50415571090)
- Full payload build: [workflow run 50415571063](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50415571063)

### Deliverable artifacts

| Payload | CI artifact | ZIP size | SHA-256 |
|---|---|---:|---|
| GUI | [Download artifact](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50415571063/artifacts/17279017660) | 940,816 bytes | `17ef860caa98e33bd731d848a48a2300cedd582614216a68886927969ea15aff` |
| Diagnostic | [Download artifact](https://github.com/morotv82-gif/-PS5-MTP-Explorer-/actions/runs/50415571063/artifacts/17278937733) | 341,709 bytes | `3d9b713bc7fef2acaabfbf8fc3fae6235dfd42ca43e86564f98e07dd27e61c6e` |

GitHub Actions artifacts are temporary; the current expiry is 2027-03-19. Rebuild from the recorded source commit if the artifacts have expired.

## Known limitations / release blockers

No physical PS5 acceptance test has been performed. Therefore the following remain unverified:

- Whether the target firmware/homebrew runtime exposes the expected `/dev/ugen` device nodes and permits the required USB Host ioctls.
- Android phone detection, MTP interface claim/release, bulk endpoint completion, and stable MTP session behavior.
- Real directory listing and file transfers in both directions.
- Disconnect/reconnect, timeout, cancellation, cleanup, and error recovery on hardware.
- Actual writable PS5 storage roots, mount paths, free-space reporting, temporary spool capacity, and journal durability.
- SDL video initialization, DualSense input, GUI rendering, and compatibility with the target firmware.

The diagnostic payload is read-only and should be used first. Follow [docs/ps5-diagnostic.md](ps5-diagnostic.md). Do not infer runtime compatibility from successful compilation or ELF header checks.

## Required physical acceptance sequence

1. Launch the diagnostic payload on the target PS5 with the Android phone unlocked and set to USB File Transfer (MTP).
2. Capture the complete output, including errno on failure, USB VID:PID, interface/endpoint details, MTP session result, storage roots, and clean-close result.
3. Confirm the GUI starts, video output is stable, and all documented DualSense controls work.
4. Verify Android and PS5 root discovery and writable/read-only reporting.
5. Run controlled small-file transfers in both directions; compare exact byte sizes and cryptographic hashes outside the payload where possible.
6. Test zero-byte, large, nested-directory, empty-directory, non-ASCII-name, conflict, cancellation, disconnect/reconnect, and destination-full cases.
7. Inspect recovery-journal behavior after interrupted uploads and a controlled process restart; do not use destructive power-loss tests on valuable data.
8. Record console firmware, homebrew loader/runtime version, phone model/Android version, cable/port, and all observed results.

A final public release should be considered only after these checks pass and the project owner selects an explicit source/binary license or distribution policy.

## Distribution policy

No license has been selected. All rights are reserved by default. This candidate is a build-validation handoff, not a grant of permission to redistribute or reuse the project.
