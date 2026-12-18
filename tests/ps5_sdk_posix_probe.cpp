#include <fcntl.h>
#include <unistd.h>

#ifndef O_NOFOLLOW
#error "PS5 SDK does not expose O_NOFOLLOW; enable the supported BSD feature visibility or choose another safe implementation."
#endif

#ifndef O_DIRECTORY
#error "PS5 SDK does not expose O_DIRECTORY; enable the supported BSD feature visibility or choose another safe implementation."
#endif

#if !defined(__BSD_VISIBLE) && !defined(__POSIX_VISIBLE)
#error "Expected BSD or POSIX feature visibility macros are not available."
#endif

int main() {
    // Taking the function address forces a link-time reference, not just a header check.
    using OpenAtFunction = int (*)(int, const char*, int, ...);
    OpenAtFunction open_at = &::openat;

    // Keep references to descriptor APIs used by the rooted filesystem helper.
    const int (*duplicate_fd)(int) = &::dup;
    int (*close_fd)(int) = &::close;

    (void)open_at;
    (void)duplicate_fd;
    (void)close_fd;
    return 0;
}
