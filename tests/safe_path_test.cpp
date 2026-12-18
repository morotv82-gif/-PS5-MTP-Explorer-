#include "mtp_explorer/safe_path.hpp"

#include <cassert>
#include <string>

using namespace mtp_explorer;

int main() {
    // Valid root-relative paths, including nested UTF-8 names.
    assert(validate_relative_path("file.bin").ok());
    assert(validate_relative_path("folder/file.bin").ok());
    assert(validate_relative_path("مجلد/ملف.bin").ok());
    assert(validate_relative_path(std::string(255, 'a')).ok());

    // Empty paths are not file paths; the adapter handles the selected root
    // separately rather than passing an empty relative file path.
    assert(!validate_relative_path("").ok());

    // Absolute paths, traversal, and platform-specific separators.
    assert(!validate_relative_path("/system/file").ok());
    assert(!validate_relative_path("\\rooted").ok());
    assert(!validate_relative_path("folder\\file").ok());
    assert(!validate_relative_path("C:/file").ok());
    assert(!validate_relative_path("../outside").ok());
    assert(!validate_relative_path("folder/../outside").ok());
    assert(!validate_relative_path("./file").ok());
    assert(!validate_relative_path("folder/.").ok());

    // Empty components and oversized components are rejected.
    assert(!validate_relative_path("folder//file").ok());
    assert(!validate_relative_path("folder/").ok());
    assert(!validate_relative_path("/").ok());
    assert(!validate_relative_path(std::string(256, 'b')).ok());

    // Control bytes, embedded NUL, and malformed UTF-8 are rejected.
    assert(!validate_relative_path(std::string("a\nfile")).ok());
    assert(!validate_relative_path(std::string("a\0b", 3)).ok());
    assert(!validate_relative_path(std::string("\xc0\xaf", 2)).ok());
    assert(!validate_relative_path(std::string("\xed\xa0\x80", 3)).ok());
    assert(!validate_relative_path(std::string("\xf4\x90\x80\x80", 4)).ok());

    // Total path length is bounded.
    assert(!validate_relative_path(std::string(4097, 'x')).ok());
    return 0;
}
