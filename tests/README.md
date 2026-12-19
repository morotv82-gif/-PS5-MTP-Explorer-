# Tests

The host suite is registered with CMake and currently contains 22 CTest targets covering transfer queue/state, copy planning and streaming, path validation, rooted POSIX file access, MTP framing/session/parsers, and upload/download bridges.

## Run locally

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

GitHub Actions run #936 passed all 22 tests in the normal build and all 22 again in an AddressSanitizer + UndefinedBehaviorSanitizer build (44 successful test executions). The suite includes USB MTP descriptor parsing, alternate-setting fallback, endpoint-count consistency, and malformed-order checks. These are host tests only. They do not validate PS5 SDK compatibility, USB hardware, PS5 storage permissions, or console execution.

Hardware integration tests must be recorded separately and must not be described as passing until run on target hardware.
