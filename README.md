# PS5 MTP Explorer

A homebrew file-transfer project exploring USB MTP connectivity between an Android phone and a jailbroken PlayStation 5.

## Project status

**Early research / prototype planning.** USB host support, MTP session handling, and PS5 storage access have not yet been implemented or validated.

## Goals

- Browse files exposed by an Android device over USB MTP.
- Transfer files in both directions when the platform APIs permit it.
- Support copying to supported PS5 storage locations.
- Provide transfer progress, speed, and clear error reporting.
- Keep the user interface separate from USB/MTP and storage backends.

## Important technical note

Android normally exposes MTP as a USB device (responder). The PS5 side therefore needs a working USB-host path and an MTP initiator/client. Detecting a connected USB device alone does not prove that MTP browsing or file transfer works.

No compatibility with a particular PS5 firmware, jailbreak environment, or USB controller is claimed until tested on real hardware.

## Planned structure

- `docs/architecture.md` — system design and technical boundaries.
- `docs/roadmap.md` — staged implementation plan.
- `src/` — implementation (to be added after validating the target SDK and build setup).
- `tests/` — tests for platform-independent components.

## Development principles

1. Verify SDK and platform capabilities before depending on them.
2. Keep experimental hardware code isolated behind interfaces.
3. Never report a transfer as successful unless the underlying operation confirms it.
4. Avoid destructive storage operations; copying is the initial scope.

## License

No license has been selected yet. All rights reserved by default until a license is added.
