#include "mtp_explorer/posix_filesystem_provider.hpp"

#include <cassert>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace mtp_explorer;

namespace {

void write_file(const std::string& path, const std::string& value) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    assert(fd >= 0);
    std::size_t offset = 0;
    while (offset < value.size()) {
        const ssize_t count = ::write(fd, value.data() + offset, value.size() - offset);
        assert(count > 0);
        offset += static_cast<std::size_t>(count);
    }
    assert(::close(fd) == 0);
}

std::string read_file(const std::string& path) {
    const int fd = ::open(path.c_str(), O_RDONLY);
    assert(fd >= 0);
    char buffer[128]{};
    const ssize_t count = ::read(fd, buffer, sizeof(buffer));
    assert(count >= 0);
    assert(::close(fd) == 0);
    return std::string(buffer, static_cast<std::size_t>(count));
}

FileEntry find_entry(const std::vector<FileEntry>& entries, const std::string& name) {
    for (const auto& entry : entries) {
        if (entry.name == name) return entry;
    }
    return {};
}

}  // namespace

int main() {
    char root_template[] = "/tmp/mtp-posix-provider-XXXXXX";
    char outside_template[] = "/tmp/mtp-posix-provider-outside-XXXXXX";
    char* root_path_raw = ::mkdtemp(root_template);
    char* outside_path_raw = ::mkdtemp(outside_template);
    assert(root_path_raw != nullptr && outside_path_raw != nullptr);
    const std::string root_path(root_path_raw);
    const std::string outside_path(outside_path_raw);

    const std::string subdir = root_path + "/subdir";
    const std::string source_path = subdir + "/source.txt";
    const std::string outside_secret = outside_path + "/secret.txt";
    assert(::mkdir(subdir.c_str(), 0700) == 0);
    assert(::mkdir((outside_path + "/secret-dir").c_str(), 0700) == 0);
    write_file(source_path, "source-data");
    write_file(outside_secret, "outside-secret");
    assert(::symlink(outside_path.c_str(), (root_path + "/escape").c_str()) == 0);

    assert(::symlink(root_path.c_str(), (root_path + "/root-link").c_str()) == 0);
    PosixFileSystemProvider provider;
    assert(!provider.add_root("bad/id", "Invalid ID", StorageKind::Internal,
                              root_path, true).ok());
    assert(!provider.add_root("alias", "Symlink root", StorageKind::Internal,
                              root_path + "/root-link", true).ok());
    assert(!provider.add_root("nested-alias", "Nested symlink root",
                              StorageKind::Internal,
                              root_path + "/escape/secret-dir", true).ok());
    assert(::unlink((root_path + "/root-link").c_str()) == 0);
    assert(provider.add_root("internal", "Internal storage", StorageKind::Internal,
                             root_path, true).ok());
    assert(!provider.add_root("internal", "Duplicate", StorageKind::Internal,
                              root_path, true).ok());
    assert(provider.add_root("readonly", "Read-only", StorageKind::External,
                             root_path, false).ok());

    std::vector<StorageRoot> roots;
    assert(provider.enumerate_roots(roots).ok());
    assert(roots.size() == 2);
    assert(roots[0].id == "internal" && roots[0].writable);
    assert(roots[1].id == "readonly" && !roots[1].writable);

    std::vector<FileEntry> entries;
    assert(provider.list_directory("internal", "", entries).ok());
    assert(find_entry(entries, "subdir").kind == EntryKind::Directory);
    assert(find_entry(entries, "escape").kind == EntryKind::Unknown);
    assert(find_entry(entries, "escape").name.empty());

    assert(provider.list_directory("internal", "subdir", entries).ok());
    const FileEntry source_entry = find_entry(entries, "source.txt");
    assert(source_entry.kind == EntryKind::File);
    assert(source_entry.path == "subdir/source.txt");
    assert(source_entry.size_known && source_entry.size_bytes == 11);
    assert(source_entry.readable && source_entry.writable);

    std::unique_ptr<FileReader> reader;
    assert(provider.open_read("internal", "subdir/source.txt", reader).ok());
    std::uint8_t read_buffer[32]{};
    std::size_t bytes_read = 0;
    assert(reader->read(read_buffer, sizeof(read_buffer), bytes_read).ok());
    assert(std::string(reinterpret_cast<char*>(read_buffer), bytes_read) == "source-data");
    assert(reader->read(read_buffer, sizeof(read_buffer), bytes_read).ok());
    assert(bytes_read == 0);
    reader.reset();

    assert(!provider.open_read("internal", "../outside-secret", reader).ok());
    assert(!provider.open_read("internal", "escape/secret.txt", reader).ok());
    std::unique_ptr<AtomicFileWriter> writer;
    assert(::symlink(outside_secret.c_str(), (subdir + "/final-link").c_str()) == 0);
    assert(!provider.open_read("internal", "subdir/final-link", reader).ok());
    assert(!provider.open_read("unknown", "subdir/source.txt", reader).ok());
    assert(provider.create_atomic_writer("internal", writer).ok());
    assert(!writer->begin("subdir/final-link", 3, true).ok());
    writer.reset();
    assert(::unlink((subdir + "/final-link").c_str()) == 0);

    assert(provider.create_atomic_writer("internal", writer).ok());
    assert(writer->begin("subdir/new.bin", 4, false).ok());
    assert(::access((subdir + "/new.bin").c_str(), F_OK) != 0);
    assert(provider.list_directory("internal", "subdir", entries).ok());
    for (const auto& entry : entries) {
        assert(entry.name.rfind(".mtp-explorer-tmp-", 0) != 0);
    }
    std::size_t bytes_written = 0;
    const std::uint8_t first[] = {'A', 'B'};
    const std::uint8_t second[] = {'C', 'D'};
    assert(writer->write(first, sizeof(first), bytes_written).ok());
    assert(bytes_written == sizeof(first));
    assert(writer->write(second, sizeof(second), bytes_written).ok());
    assert(bytes_written == sizeof(second));
    assert(writer->commit().ok());
    writer.reset();
    assert(read_file(subdir + "/new.bin") == "ABCD");

    assert(provider.create_atomic_writer("internal", writer).ok());
    assert(writer->begin("subdir/short.bin", 4, false).ok());
    const std::uint8_t short_payload[] = {'s', 'h', 't'};
    assert(writer->write(short_payload, sizeof(short_payload), bytes_written).ok());
    assert(!writer->commit().ok());
    writer->abort();
    writer.reset();
    assert(::access((subdir + "/short.bin").c_str(), F_OK) != 0);

    // A no-replace writer must not overwrite a destination that appears
    // after begin() but before commit().
    assert(provider.create_atomic_writer("internal", writer).ok());
    assert(writer->begin("subdir/race.bin", 3, false).ok());
    const std::uint8_t payload[] = {'x', 'y', 'z'};
    assert(writer->write(payload, sizeof(payload), bytes_written).ok());
    write_file(subdir + "/race.bin", "external");
    assert(!writer->commit().ok());
    writer->abort();
    writer.reset();
    assert(read_file(subdir + "/race.bin") == "external");

    // The private temporary pathname must still identify the open file at
    // commit. Replacing that name with a symlink must never publish the link.
    assert(provider.create_atomic_writer("internal", writer).ok());
    assert(writer->begin("subdir/tamper.bin", 3, false).ok());
    assert(writer->write(payload, sizeof(payload), bytes_written).ok());
    std::string temporary_name;
    DIR* scan = ::opendir(subdir.c_str());
    assert(scan != nullptr);
    while (dirent* item = ::readdir(scan)) {
        const std::string name(item->d_name);
        if (name.rfind(".mtp-explorer-tmp-", 0) == 0) {
            temporary_name = name;
            break;
        }
    }
    assert(::closedir(scan) == 0);
    assert(!temporary_name.empty());
    assert(::unlink((subdir + "/" + temporary_name).c_str()) == 0);
    assert(::symlink(outside_secret.c_str(),
                     (subdir + "/" + temporary_name).c_str()) == 0);
    assert(!writer->commit().ok());
    writer->abort();
    writer.reset();
    assert(read_file(outside_secret) == "outside-secret");
    assert(::access((subdir + "/" + temporary_name).c_str(), F_OK) != 0);

    // Replacement is allowed only when the destination is the same regular
    // file that was approved at begin().
    assert(provider.create_atomic_writer("internal", writer).ok());
    assert(!writer->begin("subdir/new.bin", 3, false).ok());
    assert(writer->begin("subdir/new.bin", 3, true).ok());
    assert(writer->write(payload, sizeof(payload), bytes_written).ok());
    assert(writer->commit().ok());
    writer.reset();
    assert(read_file(subdir + "/new.bin") == "xyz");

    std::unique_ptr<AtomicFileWriter> read_only_writer;
    assert(provider.create_atomic_writer("readonly", read_only_writer).code ==
           ErrorCode::PermissionDenied);

    assert(!provider.create_atomic_writer("missing", writer).ok());
    assert(!provider.list_directory("internal", "escape", entries).ok());

    assert(::unlink((subdir + "/source.txt").c_str()) == 0);
    assert(::unlink((subdir + "/new.bin").c_str()) == 0);
    assert(::unlink((subdir + "/race.bin").c_str()) == 0);
    assert(::unlink((root_path + "/escape").c_str()) == 0);
    assert(::rmdir(subdir.c_str()) == 0);
    assert(::rmdir(root_path.c_str()) == 0);
    assert(::unlink(outside_secret.c_str()) == 0);
    assert(::rmdir((outside_path + "/secret-dir").c_str()) == 0);
    assert(::rmdir(outside_path.c_str()) == 0);
    return 0;
}
