# Tests

The host suite is registered with CMake and currently contains 21 CTest targets covering transfer queue/state, copy planning and streaming, path validation, rooted POSIX file access, MTP framing/session/parsers, and upload/download bridges.

## Run locally

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

GitHub Actions run #915 passed all 21 tests in the normal build and all 21 again in an AddressSanitizer + UndefinedBehaviorSanitizer build. These are host tests only. They do not validate PS5 SDK compatibility, USB hardware, PS5 storage permissions, or console execution.

Hardware integration tests must be recorded separately and must not be described as passing until run on target hardware.
