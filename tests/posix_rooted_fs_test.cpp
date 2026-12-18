#include "mtp_explorer/posix_rooted_fs.hpp"

#include <cassert>
#include <cerrno>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>

using namespace mtp_explorer;

int main() {
    char root_template[] = "/tmp/mtp-rooted-fs-XXXXXX";
    char outside_template[] = "/tmp/mtp-rooted-outside-XXXXXX";
    char* root_path = ::mkdtemp(root_template);
    char* outside_path = ::mkdtemp(outside_template);
    assert(root_path != nullptr && outside_path != nullptr);

    const int root_fd = ::open(root_path, O_RDONLY | O_DIRECTORY);
    assert(root_fd >= 0);
    const int outside_fd = ::open(outside_path, O_RDONLY | O_DIRECTORY);
    assert(outside_fd >= 0);

    assert(::mkdir((std::string(root_path) + "/safe").c_str(), 0700) == 0);
    assert(::mkdir((std::string(outside_path) + "/secret").c_str(), 0700) == 0);
    assert(::symlink(outside_path, (std::string(root_path) + "/escape").c_str()) == 0);
    assert(::symlink((std::string(outside_path) + "/secret").c_str(),
                     (std::string(root_path) + "/safe/link").c_str()) == 0);

    int fd = -1;
    assert(open_file_beneath(root_fd, "safe/new-file.bin",
                             O_WRONLY | O_CREAT | O_EXCL, 0600, fd).ok());
    assert(fd >= 0);
    const char payload[] = "safe";
    assert(::write(fd, payload, sizeof(payload)) == sizeof(payload));
    ::close(fd);

    assert(!open_file_beneath(root_fd, "../outside",
                              O_RDONLY, 0, fd).ok());
    assert(fd == -1);
    assert(!open_file_beneath(root_fd, "escape/secret",
                              O_RDONLY | O_DIRECTORY, 0, fd).ok());
    assert(fd == -1);
    assert(!open_file_beneath(root_fd, "safe/link",
                              O_RDONLY | O_DIRECTORY, 0, fd).ok());
    assert(fd == -1);

    // Existing symlink destinations are not followed, even when the final
    // component is opened for writing.
    assert(!open_file_beneath(root_fd, "escape",
                              O_WRONLY | O_CREAT, 0600, fd).ok());
    assert(fd == -1);

    ::close(outside_fd);
    ::close(root_fd);
    ::unlink((std::string(root_path) + "/safe/new-file.bin").c_str());
    ::unlink((std::string(root_path) + "/safe/link").c_str());
    ::unlink((std::string(root_path) + "/escape").c_str());
    ::rmdir((std::string(root_path) + "/safe").c_str());
    ::rmdir(root_path);
    ::rmdir((std::string(outside_path) + "/secret").c_str());
    ::rmdir(outside_path);
    return 0;
}
