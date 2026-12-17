# PS4 MTP Explorer portability review

Reviewed upstream project: https://github.com/nueex/ps-mtp-explorer
Reviewed revision: current `main` tree inspected on 2026-12-18.
Purpose: decide what can accelerate this PS5 project without assuming PS4 binaries or APIs work on PS5.

## Decision

**Reuse the protocol and application design as a reference; do not port the PS4 hardware adapter or PS4 executable as-is.**

The upstream project is highly relevant: it already implements a complete MTP initiator, Android device discovery/selection, bidirectional object transfer, file browsing, storage abstraction, and a substantial controller-driven UI. Its source tree is much more useful than starting the MTP protocol and file-manager behavior from scratch.

However, its hardware adapter is explicitly PS4/OpenOrbis-specific and calls PS4 system-module and kernel APIs. It is not a portable USB Host backend.

## Reusable technical areas

- `include/psmtp/mtp.h` and `src/mtp.c`: MTP protocol model, transaction framing, response validation, device/storage/object information parsing, object enumeration, reads/writes, and session lifecycle. This can guide or potentially be ported as a separately licensed/attributed component, subject to the upstream license scope and dependency review.
- `src/usb_select.c` and `include/psmtp/usb_select.h`: USB configuration descriptor parsing and MTP interface/endpoint selection. Useful protocol-level logic once PS5 can provide descriptors.
- `src/copy.c`, `src/copy_plan.c`, `include/psmtp/copy.h`: copy planning and provider-independent file-operation behavior.
- `src/transfer_meter.c`, `src/sparse_verify.c`, `src/sha256.c`: transfer reporting and integrity ideas.
- `src/browser.c`, `src/navigator.c`, and UI sources: file-browser interaction and controller UX reference.
- `src/usb_module.c`: lifecycle/ownership pattern for optional module loading is conceptually useful, but its PS4 implementation must not be copied as a PS5 API assumption.

## Why the PS4 USB adapter is not directly portable

The upstream `src/ps4/usb_ps4.c` includes PS4-specific headers such as `orbis/Usbd.h` and `orbis/Sysmodule.h`, then:
- loads/checks the PS4 `ORBIS_SYSMODULE_USBD` module;
- finds `libSceUsbd` using PS4 kernel module enumeration;
- resolves PS4 USB functions dynamically with `sceKernelDlsym`;
- uses PS4-specific device handles and system ABI declarations;
- claims interfaces and performs control/bulk transfers through those resolved functions.

Those calls, module identifiers, ABI layouts, and runtime assumptions are not evidence of equivalent PS5 APIs. Do not carry the PS4 adapter across until each PS5 symbol, ABI, and behavior is independently established.

The upstream project itself marks the adapter experimental and its build guide describes an OpenOrbis PS4 Toolchain target. Its documented tested environments are PS4 firmware/GoldHEN combinations, not PS5/etaHEN.

## Licensing / provenance caution

The upstream repository describes its original work as GPL-3.0-or-later, but its own `LICENSING.md` says the complete source bundle/application is not cleared for redistribution because inherited `libjbc` permissions and some third-party assets remain unresolved. Therefore:
- Do not copy the whole repository or its PS4 adapter into this project.
- Any reuse of GPL-covered upstream source must preserve applicable copyright/license notices and comply with GPL terms.
- Avoid importing the upstream `libjbc` code or uncleared assets.
- Prefer using the protocol implementation as a technical reference until a specific file/component's licensing and dependency scope is verified.

## Recommended implementation plan for this PS5 project

1. Keep our provider interfaces and transfer core; they provide a clean platform boundary.
2. Use the upstream MTP protocol and descriptor-selection logic as the reference for implementing a PS5-compatible MTP layer. Before copying source, check exact file scope and notices.
3. Investigate PS5 USB module exports and device access independently; do not reuse PS4 `sceKernelDlsym`, module IDs, or ABI assumptions.
4. Build a small PS5-only diagnostic that proves USB enumeration and descriptor reads.
5. Once transport works, connect it to the MTP layer and prove GetDeviceInfo, storage enumeration, directory listing, then one small file read/write.
6. Port the file-manager UX only after a PS5 UI/runtime target is verified.

## Source references

- Upstream repository: https://github.com/nueex/ps-mtp-explorer
- MTP protocol: `include/psmtp/mtp.h`, `src/mtp.c`
- USB descriptor selection: `include/psmtp/usb_select.h`, `src/usb_select.c`
- PS4 adapter: `src/ps4/usb_ps4.c`
- Build guide: `BUILD.md`
- Licensing scope: `LICENSING.md`, `LICENSE_SCOPE.json`
