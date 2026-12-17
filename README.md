# PS5 MTP Explorer

A homebrew file-transfer project exploring USB MTP connectivity between an Android phone and a jailbroken PlayStation 5.

## Project status

**Early prototype foundation.** The platform-independent transfer model, provider contracts, and initial tests are in place. A real PS5 USB-host backend, MTP transport, and PS5 storage backend are **not implemented or validated**.

## Goals

- Browse files exposed by an Android device over USB MTP.
- Transfer files in both directions when the platform APIs permit it.
- Support copying to supported PS5 storage locations.
- Provide transfer progress, speed, cancellation, and clear error reporting.
- Keep the user interface separate from USB/MTP and storage backends.

## Important technical note

Android normally exposes MTP as a USB device (responder). The PS5 side therefore needs a working USB-host path and an MTP initiator/client. Detecting a connected USB device alone does not prove that MTP browsing or file transfer works.

The inspected PS5 Payload SDK header does not currently provide a documented USB-host or MTP client API. No compatibility with a particular PS5 firmware, jailbreak environment, or USB controller is claimed until tested on real hardware.

## Repository layout

- `include/mtp_explorer/` — provider-neutral models and backend interfaces.
- `src/core/` — platform-independent application logic.
- `tests/` — lightweight unit tests.
- `docs/architecture.md` — system design and technical boundaries.
- `docs/usb-mtp-research.md` — confirmed findings and open USB/MTP questions.
- `docs/roadmap.md` — staged implementation plan.

## Build the portable core

Requires CMake 3.16+ and a C++17 compiler:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The portable transfer-core test was compiled and run successfully in a host environment. This does **not** constitute a PS5 SDK build or hardware test.

## Development principles

1. Verify SDK and platform capabilities before depending on them.
2. Keep experimental hardware code isolated behind interfaces.
3. Never report a transfer as successful unless the underlying operation confirms it.
4. Avoid destructive storage operations; copying is the initial scope.
5. Stream large files; do not buffer entire transfers in memory.

## License

No license has been selected yet. All rights reserved by default until a license is added.
