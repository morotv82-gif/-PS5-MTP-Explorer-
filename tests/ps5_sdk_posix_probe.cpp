#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

extern "C" {
#include <ps5/payload_main.h>
}

// The SDK's CRT exports this libkernel import under the symbol name
// "_openat", but its public declaration is intentionally generic
// (uint64_t(void)). Give the import a private C identifier with the POSIX
// call signature so the compiler checks our call sites without conflicting
// with the SDK's generic declaration.
extern "C" int ps5_openat_import(int directory_fd,
                                 const char* path,
                                 int flags,
                                 ...) __asm__("_openat");

#ifndef O_NOFOLLOW
#error "PS5 SDK does not expose O_NOFOLLOW; enable supported BSD feature visibility."
#endif

#ifndef O_DIRECTORY
#error "PS5 SDK does not expose O_DIRECTORY; enable supported BSD feature visibility."
#endif

#if !defined(__BSD_VISIBLE) && !defined(__POSIX_VISIBLE)
#error "Expected BSD or POSIX feature visibility macros are not available."
#endif

using PosixOpenAtDeclaration = decltype(&::openat);
using DupFunction = int (*)(int);
using CloseFunction = int (*)(int);
using FsyncFunction = int (*)(int);
using RenameFunction = int (*)(const char*, const char*);
using ReadFunction = ssize_t (*)(int, void*, size_t);
using WriteFunction = ssize_t (*)(int, const void*, size_t);

static auto openat_import = &ps5_openat_import;
static DupFunction duplicate_fd = &::dup;
static CloseFunction close_fd = &::close;
static FsyncFunction sync_fd = &::fsync;
static RenameFunction rename_file = &::rename;
static ReadFunction read_file = &::read;
static WriteFunction write_file = &::write;

extern "C" int payload_main(struct payload_args*) {
    (void)sizeof(PosixOpenAtDeclaration);
    (void)openat_import;
    (void)duplicate_fd;
    (void)close_fd;
    (void)sync_fd;
    (void)rename_file;
    (void)read_file;
    (void)write_file;
    return 0;
}
