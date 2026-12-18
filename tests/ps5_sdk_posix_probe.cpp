#include <fcntl.h>
#include <unistd.h>

extern "C" {
#include <ps5/libkernel.h>
#include <ps5/payload_main.h>
}

#ifndef O_NOFOLLOW
#error "PS5 SDK does not expose O_NOFOLLOW; enable supported BSD feature visibility."
#endif

#ifndef O_DIRECTORY
#error "PS5 SDK does not expose O_DIRECTORY; enable supported BSD feature visibility."
#endif

#if !defined(__BSD_VISIBLE) && !defined(__POSIX_VISIBLE)
#error "Expected BSD or POSIX feature visibility macros are not available."
#endif

// This verifies that the POSIX declaration is visible in the SDK headers.
// It deliberately does not take its address: this SDK exposes an imported
// libkernel entry named _openat, not a directly linked openat wrapper.
using PosixOpenAtDeclaration = decltype(&::openat);

// The SDK CRT generates C-linkage import stubs for _openat, dup, and close.
// The _openat declaration is intentionally generic in this SDK, so cast only
// its address to the POSIX-shaped signature used by the application.
using OpenAtImport = int (*)(int, const char*, int, ...);
using DupFunction = int (*)(int);
using CloseFunction = int (*)(int);

static OpenAtImport openat_import =
    reinterpret_cast<OpenAtImport>(&::_openat);
static DupFunction duplicate_fd = &::dup;
static CloseFunction close_fd = &::close;

extern "C" int payload_main(struct payload_args*) {
    (void)sizeof(PosixOpenAtDeclaration);
    (void)openat_import;
    (void)duplicate_fd;
    (void)close_fd;
    return 0;
}
