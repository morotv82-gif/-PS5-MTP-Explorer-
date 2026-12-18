# Tests

The host suite currently contains 39 CTest targets covering transfer queues and managers, path and rooted-filesystem safety, copy planning/execution, MTP parsing/session/wire behavior, upload/download adapters, persistent upload-journal recovery, USB descriptor parsing, and fake transport integration.

Run the suite with:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

Host tests use fake transports and temporary directories. They do not exercise PS5 kernel USB ioctls, real device nodes, physical Android devices, real storage mounts, DualSense input, or on-console payload execution. PS5 SDK compile/link workflows are separate checks and must not be described as hardware integration tests.
