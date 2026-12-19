#include "mtp_explorer/posix_filesystem_provider.hpp"

#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using namespace mtp_explorer;

struct InjectedFailures {
    bool fail_next_directory_fsync{false};
    bool fail_next_staging_unlink{false};
};

static int injected_fsync(void* opaque, int fd) {
    auto& failures = *static_cast<InjectedFailures*>(opaque);
    struct stat info{};
    if (failures.fail_next_directory_fsync && ::fstat(fd, &info) == 0 &&
        S_ISDIR(info.st_mode)) {
        failures.fail_next_directory_fsync = false;
        errno = EIO;
        return -1;
    }
    return ::fsync(fd);
}

static int injected_unlinkat(void* opaque, int directory_fd,
                             const char* path, int flags) {
    auto& failures = *static_cast<InjectedFailures*>(opaque);
    if (failures.fail_next_staging_unlink &&
        std::string(path).find(".mtp-upload-") == 0) {
        failures.fail_next_staging_unlink = false;
        errno = EACCES;
        return -1;
    }
    return ::unlinkat(directory_fd, path, flags);
}

static std::string read_all(FileReader& reader) {
    std::uint8_t buffer[64]{};
    std::size_t count = 0;
    assert(reader.read(buffer, sizeof(buffer), count).ok());
    return std::string(reinterpret_cast<const char*>(buffer), count);
}

int main() {
    char root_template[] = "/tmp/mtp-provider-root-XXXXXX";
    char outside_template[] = "/tmp/mtp-provider-outside-XXXXXX";
    char* root_path = ::mkdtemp(root_template);
    char* outside_path = ::mkdtemp(outside_template);
    assert(root_path && outside_path);

    const int root_fd = ::open(root_path, O_RDONLY | O_DIRECTORY);
    const int outside_fd = ::open(outside_path, O_RDONLY | O_DIRECTORY);
    assert(root_fd >= 0 && outside_fd >= 0);
    assert(::mkdir((std::string(root_path) + "/sub").c_str(), 0700) == 0);
    const int existing_fd = ::open((std::string(root_path) + "/existing.bin").c_str(),
                                   O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(existing_fd >= 0);
    const char old_data[] = "old";
    assert(::write(existing_fd, old_data, sizeof(old_data) - 1) ==
           static_cast<ssize_t>(sizeof(old_data) - 1));
    ::close(existing_fd);

    assert(::mkdir((std::string(outside_path) + "/secret").c_str(), 0700) == 0);
    const int secret_fd = ::open((std::string(outside_path) + "/secret/data.bin").c_str(),
                                 O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(secret_fd >= 0);
    const char secret_data[] = "secret";
    assert(::write(secret_fd, secret_data, sizeof(secret_data) - 1) ==
           static_cast<ssize_t>(sizeof(secret_data) - 1));
    ::close(secret_fd);
    assert(::symlink(outside_path, (std::string(root_path) + "/escape").c_str()) == 0);

    const int link_target_fd = ::open(
        (std::string(outside_path) + "/link-target.bin").c_str(),
        O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(link_target_fd >= 0);
    const char link_target_data[] = "must-survive";
    assert(::write(link_target_fd, link_target_data,
                   sizeof(link_target_data) - 1) ==
           static_cast<ssize_t>(sizeof(link_target_data) - 1));
    ::close(link_target_fd);
    assert(::symlink((std::string(outside_path) + "/link-target.bin").c_str(),
                     (std::string(root_path) + "/linked.bin").c_str()) == 0);

    std::unique_ptr<PosixFileSystemProvider> provider;
    const std::vector<PosixStorageRootConfig> configs{
        {"internal", "Console Storage", StorageKind::Internal, true, root_fd}
    };
    assert(PosixFileSystemProvider::create(configs, provider).ok());
    assert(provider != nullptr);

    std::vector<StorageRoot> roots;
    assert(provider->enumerate_roots(roots).ok());
    assert(roots.size() == 1 && roots[0].id == "internal" && roots[0].writable);

    std::vector<FileEntry> entries;
    assert(provider->list_directory("internal", "", entries).ok());
    assert(entries.size() == 2);
    assert(entries[0].name == "existing.bin");
    assert(entries[1].name == "sub");

    std::unique_ptr<FileReader> reader;
    assert(provider->open_read("internal", "existing.bin", reader).ok());
    assert(read_all(*reader) == "old");
    reader.reset();

    // Directory creation is root-confined, idempotent for directories, and
    // refuses to reinterpret an existing file or symlink as a folder.
    assert(provider->create_directory("internal", "new").ok());
    assert(provider->create_directory("internal", "new/deep").ok());
    assert(provider->create_directory("internal", "new").ok());
    assert(provider->create_directory("internal", "existing.bin").code == ErrorCode::IoError);
    assert(provider->create_directory("internal", "escape/created").code ==
           ErrorCode::InvalidArgument);
    assert(provider->create_directory("internal", "../outside").code ==
           ErrorCode::InvalidArgument);

    std::unique_ptr<AtomicFileWriter> writer;
    assert(provider->create_atomic_writer("internal", writer).ok());
    assert(writer->begin("sub/new.bin", 4, false).ok());
    const std::uint8_t payload[] = {'s','a','f','e'};
    std::size_t written = 0;
    assert(writer->write(payload, sizeof(payload), written).ok());
    assert(written == sizeof(payload));
    assert(writer->commit().ok());

    assert(provider->open_read("internal", "sub/new.bin", reader).ok());
    assert(read_all(*reader) == "safe");
    reader.reset();

    assert(provider->create_atomic_writer("internal", writer).ok());
    assert(writer->begin("existing.bin", 3, false).code == ErrorCode::IoError);
    assert(writer->begin("existing.bin", 3, true).ok());
    const std::uint8_t replacement[] = {'n','e','w'};
    assert(writer->write(replacement, sizeof(replacement), written).ok());
    assert(writer->commit().ok());
    assert(provider->open_read("internal", "existing.bin", reader).ok());
    assert(read_all(*reader) == "new");
    reader.reset();

    // An existing symlink is rejected as a replacement target; its referent
    // must remain byte-for-byte unchanged.
    assert(provider->create_atomic_writer("internal", writer).ok());
    assert(writer->begin("linked.bin", sizeof(payload), true).code ==
           ErrorCode::InvalidArgument);
    const int verify_link_target_fd = ::open(
        (std::string(outside_path) + "/link-target.bin").c_str(), O_RDONLY);
    assert(verify_link_target_fd >= 0);
    char link_target_verify[32]{};
    assert(::read(verify_link_target_fd, link_target_verify,
                  sizeof(link_target_verify)) ==
           static_cast<ssize_t>(sizeof(link_target_data) - 1));
    ::close(verify_link_target_fd);
    assert(std::string(link_target_verify) == "must-survive");

    // A short write cannot publish over the existing destination.
    assert(provider->create_atomic_writer("internal", writer).ok());
    assert(writer->begin("existing.bin", 4, true).ok());
    assert(writer->write(replacement, sizeof(replacement), written).ok());
    assert(written == sizeof(replacement));
    assert(!writer->commit().ok());
    writer->abort();
    assert(provider->open_read("internal", "existing.bin", reader).ok());
    assert(read_all(*reader) == "new");
    reader.reset();

    // A destination created after begin() wins the no-overwrite race. The
    // writer must fail closed and remove its private staging file.
    assert(provider->create_atomic_writer("internal", writer).ok());
    assert(writer->begin("sub/race.bin", sizeof(payload), false).ok());
    assert(writer->write(payload, sizeof(payload), written).ok());
    const int raced_fd = ::open((std::string(root_path) + "/sub/race.bin").c_str(),
                                O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(raced_fd >= 0);
    const char raced_data[] = "keep";
    assert(::write(raced_fd, raced_data, sizeof(raced_data) - 1) ==
           static_cast<ssize_t>(sizeof(raced_data) - 1));
    ::close(raced_fd);
    assert(!writer->commit().ok());
    assert(provider->open_read("internal", "sub/race.bin", reader).ok());
    assert(read_all(*reader) == "keep");
    reader.reset();
    assert(provider->list_directory("internal", "sub", entries).ok());
    for (const auto& entry : entries)
        assert(entry.name.find(".mtp-upload-") != 0);

    // If a symlink is raced into the destination after begin(), renameat()
    // must replace the link itself, never write through it to the external file.
    assert(provider->create_atomic_writer("internal", writer).ok());
    assert(writer->begin("raced-link.bin", sizeof(payload), true).ok());
    assert(writer->write(payload, sizeof(payload), written).ok());
    assert(::symlink((std::string(outside_path) + "/link-target.bin").c_str(),
                     (std::string(root_path) + "/raced-link.bin").c_str()) == 0);
    assert(writer->commit().ok());
    struct stat raced_link_info{};
    assert(::lstat((std::string(root_path) + "/raced-link.bin").c_str(),
                   &raced_link_info) == 0);
    assert(S_ISREG(raced_link_info.st_mode));
    const int verify_after_race_fd = ::open(
        (std::string(outside_path) + "/link-target.bin").c_str(), O_RDONLY);
    assert(verify_after_race_fd >= 0);
    std::memset(link_target_verify, 0, sizeof(link_target_verify));
    assert(::read(verify_after_race_fd, link_target_verify,
                  sizeof(link_target_verify)) ==
           static_cast<ssize_t>(sizeof(link_target_data) - 1));
    ::close(verify_after_race_fd);
    assert(std::string(link_target_verify) == "must-survive");

    // Inject a parent-directory fsync failure after publication. The final
    // file exists, so this is a completed operation with a durability warning.
    InjectedFailures failures{};
    failures.fail_next_directory_fsync = true;
    const PosixFileSystemOperations injected_ops{
        &failures, injected_fsync, injected_unlinkat
    };
    std::unique_ptr<PosixFileSystemProvider> fault_provider;
    assert(PosixFileSystemProvider::create(configs, fault_provider,
                                           &injected_ops).ok());
    std::unique_ptr<AtomicFileWriter> fault_writer;
    assert(fault_provider->create_atomic_writer("internal", fault_writer).ok());
    assert(fault_writer->begin("sub/fsync-warning.bin", sizeof(payload), true).ok());
    assert(fault_writer->write(payload, sizeof(payload), written).ok());
    const Status fsync_warning = fault_writer->commit();
    assert(fsync_warning.ok());
    assert(fsync_warning.code == ErrorCode::CompletedWithWarning);
    assert(fsync_warning.message.find("crash durability is uncertain") != std::string::npos);
    assert(fault_provider->open_read("internal", "sub/fsync-warning.bin", reader).ok());
    assert(read_all(*reader) == std::string(reinterpret_cast<const char*>(payload), sizeof(payload)));
    reader.reset();

    // linkat has already published the destination when staging cleanup fails.
    // The writer retains the parent descriptor and destructor retries unlinkat.
    failures.fail_next_staging_unlink = true;
    assert(fault_provider->create_atomic_writer("internal", fault_writer).ok());
    assert(fault_writer->begin("sub/unlink-warning.bin", sizeof(payload), false).ok());
    assert(fault_writer->write(payload, sizeof(payload), written).ok());
    const Status unlink_warning = fault_writer->commit();
    assert(unlink_warning.ok());
    assert(unlink_warning.code == ErrorCode::CompletedWithWarning);
    assert(fault_provider->open_read("internal", "sub/unlink-warning.bin", reader).ok());
    assert(read_all(*reader) == std::string(reinterpret_cast<const char*>(payload), sizeof(payload)));
    reader.reset();
    fault_writer.reset();
    assert(fault_provider->list_directory("internal", "sub", entries).ok());
    for (const auto& entry : entries)
        assert(entry.name.find(".mtp-upload-") != 0);

    // mkdirat also changes the filesystem before parent fsync; report that
    // the directory exists while making its durability warning explicit.
    failures.fail_next_directory_fsync = true;
    const Status directory_warning =
        fault_provider->create_directory("internal", "sync-warning-dir");
    assert(directory_warning.ok());
    assert(directory_warning.code == ErrorCode::CompletedWithWarning);
    struct stat warning_directory_info{};
    assert(::stat((std::string(root_path) + "/sync-warning-dir").c_str(),
                  &warning_directory_info) == 0);
    assert(S_ISDIR(warning_directory_info.st_mode));
    fault_provider.reset();

    assert(!provider->open_read("internal", "../outside/data.bin", reader).ok());
    assert(!provider->open_read("internal", "escape/secret/data.bin", reader).ok());
    assert(!provider->list_directory("internal", "escape", entries).ok());

    std::unique_ptr<PosixFileSystemProvider> read_only;
    const std::vector<PosixStorageRootConfig> read_only_config{
        {"readonly", "Read Only", StorageKind::External, false, root_fd}
    };
    assert(PosixFileSystemProvider::create(read_only_config, read_only).ok());
    std::unique_ptr<AtomicFileWriter> denied;
    assert(read_only->create_atomic_writer("readonly", denied).code ==
           ErrorCode::PermissionDenied);
    assert(read_only->create_directory("readonly", "blocked").code ==
           ErrorCode::PermissionDenied);

    read_only.reset();
    provider.reset();
    ::close(outside_fd);
    ::close(root_fd);
    ::unlink((std::string(root_path) + "/sub/new.bin").c_str());
    ::unlink((std::string(root_path) + "/sub/race.bin").c_str());
    ::unlink((std::string(root_path) + "/sub/fsync-warning.bin").c_str());
    ::unlink((std::string(root_path) + "/sub/unlink-warning.bin").c_str());
    ::rmdir((std::string(root_path) + "/sub").c_str());
    ::rmdir((std::string(root_path) + "/sync-warning-dir").c_str());
    ::rmdir((std::string(root_path) + "/new/deep").c_str());
    ::rmdir((std::string(root_path) + "/new").c_str());
    ::unlink((std::string(root_path) + "/existing.bin").c_str());
    ::unlink((std::string(root_path) + "/escape").c_str());
    ::unlink((std::string(root_path) + "/linked.bin").c_str());
    ::unlink((std::string(root_path) + "/raced-link.bin").c_str());
    ::rmdir(root_path);
    ::unlink((std::string(outside_path) + "/link-target.bin").c_str());
    ::unlink((std::string(outside_path) + "/secret/data.bin").c_str());
    ::rmdir((std::string(outside_path) + "/secret").c_str());
    ::rmdir(outside_path);
    return 0;
}
