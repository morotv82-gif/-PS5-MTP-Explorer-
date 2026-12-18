#include "ps5_storage_root_registry.hpp"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {

struct Candidate {
    const char* path;
    const char* id;
    const char* label;
    mtp_explorer::StorageKind kind;
};

constexpr Candidate kCandidates[] = {
    {"/data", "data", "PS5 Data", mtp_explorer::StorageKind::Internal},
    {"/mnt/ext1", "ext1", "M.2 Storage", mtp_explorer::StorageKind::External},
    {"/mnt/ext0", "ext0", "Extended USB Storage", mtp_explorer::StorageKind::External},
    {"/mnt/usb0", "usb0", "USB Drive 0", mtp_explorer::StorageKind::External},
    {"/mnt/usb1", "usb1", "USB Drive 1", mtp_explorer::StorageKind::External},
    {"/mnt/usb2", "usb2", "USB Drive 2", mtp_explorer::StorageKind::External},
    {"/mnt/usb3", "usb3", "USB Drive 3", mtp_explorer::StorageKind::External},
    {"/mnt/usb4", "usb4", "USB Drive 4", mtp_explorer::StorageKind::External},
    {"/mnt/usb5", "usb5", "USB Drive 5", mtp_explorer::StorageKind::External},
    {"/mnt/usb6", "usb6", "USB Drive 6", mtp_explorer::StorageKind::External},
    {"/mnt/usb7", "usb7", "USB Drive 7", mtp_explorer::StorageKind::External}
};

bool supports_safe_no_replace_publication(int root_fd) noexcept {
    static std::atomic<std::uint64_t> sequence{1};
    const std::string base = ".mtp-probe-" + std::to_string(::getpid()) +
        "-" + std::to_string(sequence.fetch_add(1, std::memory_order_relaxed));
    const std::string first = base + "-a";
    const std::string second = base + "-b";

    const int fd = ::openat(root_fd, first.c_str(),
        O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) return false;

    const char marker = 'x';
    const ssize_t written = ::write(fd, &marker, 1);
    const int close_result = ::close(fd);
    if (written != 1 || close_result != 0) {
        (void)::unlinkat(root_fd, first.c_str(), 0);
        return false;
    }

    const bool linked = ::linkat(root_fd, first.c_str(),
                                 root_fd, second.c_str(), 0) == 0;
    const bool second_cleaned = !linked ||
        ::unlinkat(root_fd, second.c_str(), 0) == 0;
    const bool first_cleaned = ::unlinkat(root_fd, first.c_str(), 0) == 0;
    return linked && second_cleaned && first_cleaned;
}

} // namespace

Ps5StorageRootRegistry::~Ps5StorageRootRegistry() {
    clear();
}

void Ps5StorageRootRegistry::clear() noexcept {
    for (int fd : owned_descriptors_) {
        if (fd >= 0) (void)::close(fd);
    }
    owned_descriptors_.clear();
    configs_.clear();
}

mtp_explorer::Status Ps5StorageRootRegistry::discover() {
    clear();
    for (const Candidate& candidate : kCandidates) {
        const int fd = ::open(candidate.path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (fd < 0) continue;

        struct stat info{};
        if (::fstat(fd, &info) < 0 || !S_ISDIR(info.st_mode)) {
            (void)::close(fd);
            continue;
        }

        const bool permission_writable =
            ::access(candidate.path, W_OK | X_OK) == 0;
        const bool atomic_publish_supported =
            permission_writable && supports_safe_no_replace_publication(fd);
        const bool writable = permission_writable && atomic_publish_supported;

        owned_descriptors_.push_back(fd);
        configs_.push_back({
            candidate.id, candidate.label, candidate.kind, writable, fd
        });
    }
    return mtp_explorer::Status::success();
}
