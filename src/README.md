# Source code

## Current layout

- `core/` contains the platform-neutral MTP protocol/session, parsers, file-transfer bridges, copy planning, browser state, transfer queue, progress/rate accounting, path validation, and a POSIX rooted-filesystem reference helper.
- `include/mtp_explorer/` contains provider contracts and public interfaces.
- `../tests/` contains host-side fake-transport and in-memory provider tests.

## Platform integration status

The concrete PS5 USB Host adapter, concrete PS5 filesystem provider, PS5 payload entry point, controller UI, and SDK-specific build integration have **not** been implemented. Keep these behind the existing provider/transport interfaces, and do not substitute guessed PS4 symbols or unverified PS5 APIs.
