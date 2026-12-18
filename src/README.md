# Source code

The implementation is organized into a provider-neutral C++17 core and PS5-specific platform adapters. The core includes MTP container/session and wire-protocol handling, device/storage/object browsing, file readers and atomic writers, a persistent pending-upload journal, rooted POSIX filesystem access, transfer planning/queues, and provider-to-provider copy orchestration.

The PS5 platform directory contains an experimental USB host/MTP adapter, runtime storage-root discovery, and an SDL2/DualSense GUI payload. These platform components compile against the pinned PS5 SDK toolchains, but device-node access, USB interface operations, controller behavior, mount permissions, and actual transfers still require physical-console validation.

Keep hardware-dependent operations behind provider interfaces. Host tests validate portable logic and fake transports; they do not substitute for target-hardware tests.
