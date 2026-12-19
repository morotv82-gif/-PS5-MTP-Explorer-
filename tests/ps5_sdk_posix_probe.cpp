#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <unistd.h>

#ifndef O_NOFOLLOW
#error "PS5 SDK does not expose O_NOFOLLOW; safe rooted traversal requires it."
#endif

#ifndef O_DIRECTORY
#error "PS5 SDK does not expose O_DIRECTORY; safe rooted traversal requires it."
#endif

#ifndef AT_SYMLINK_NOFOLLOW
#error "PS5 SDK does not expose AT_SYMLINK_NOFOLLOW; symlink-safe metadata checks require it."
#endif

#if !defined(__BSD_VISIBLE) && !defined(__POSIX_VISIBLE)
#error "Expected BSD or POSIX feature visibility macros are not available."
#endif

int main() {
    // Taking function addresses forces link-time references, not just header checks.
    using OpenAtFunction = int (*)(int, const char*, int, ...);
    OpenAtFunction open_at = &::openat;
    int (*duplicate_fd)(int) = &::dup;
    int (*close_fd)(int) = &::close;
    int (*stat_at)(int, const char*, struct stat*, int) = &::fstatat;
    DIR* (*open_dir_fd)(int) = &::fdopendir;
    int (*access_at)(int, const char*, int, int) = &::faccessat;
    int (*link_at)(int, const char*, int, const char*, int) = &::linkat;
    int (*rename_at)(int, const char*, int, const char*) = &::renameat;
    int (*unlink_at)(int, const char*, int) = &::unlinkat;
    int (*sync_fd)(int) = &::fsync;
    int (*stat_fd)(int, struct stat*) = &::fstat;
    int (*get_mounts)(struct statfs**, int) = &::getmntinfo;

    (void)open_at;
    (void)duplicate_fd;
    (void)close_fd;
    (void)stat_at;
    (void)open_dir_fd;
    (void)access_at;
    (void)link_at;
    (void)rename_at;
    (void)unlink_at;
    (void)sync_fd;
    (void)stat_fd;
    (void)get_mounts;
    return 0;
}
