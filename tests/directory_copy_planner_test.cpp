#include "mtp_explorer/directory_copy_planner.hpp"
#include <cassert>
#include <map>
#include <string>
#include <vector>
using namespace mtp_explorer;

class TreeProvider final : public FileSystemProvider {
public:
    std::map<std::string, std::vector<FileEntry>> tree;
    Status enumerate_roots(std::vector<StorageRoot>& roots) override {
        roots = {{"root", "Root", StorageKind::Internal, true}};
        return Status::success();
    }
    Status list_directory(const std::string& root, const std::string& path,
                          std::vector<FileEntry>& entries) override {
        if (root != "root") return Status::failure(ErrorCode::InvalidArgument, "bad root");
        auto it = tree.find(path);
        if (it == tree.end()) return Status::failure(ErrorCode::InvalidArgument, "missing directory");
        entries = it->second;
        return Status::success();
    }
    Status open_read(const std::string&, const std::string&,
                     std::unique_ptr<FileReader>&) override {
        return Status::failure(ErrorCode::NotImplemented, "unused");
    }
    Status create_atomic_writer(const std::string&,
                                std::unique_ptr<AtomicFileWriter>&) override {
        return Status::failure(ErrorCode::NotImplemented, "unused");
    }
};

static FileEntry dir(const std::string& name, const std::string& parent = "") {
    FileEntry e{}; e.name=name; e.path=parent.empty()?name:parent+"/"+name;
    e.object_id=e.path; e.kind=EntryKind::Directory; e.readable=true; return e;
}
static FileEntry file(const std::string& name, const std::string& parent = "",
                      bool readable = true, bool known = true) {
    FileEntry e{}; e.name=name; e.path=parent.empty()?name:parent+"/"+name;
    e.object_id=e.path; e.kind=EntryKind::File; e.size_bytes=7;
    e.size_known=known; e.readable=readable; return e;
}
static bool cancel_now(void*) { return true; }

int main() {
    TreeProvider source, destination;
    source.tree[""] = {dir("alpha"), file("root.txt"), dir("empty")};
    source.tree["alpha"] = {dir("nested", "alpha"), file("a.txt", "alpha"),
                            file("skip.bin", "alpha", false)};
    source.tree["alpha/nested"] = {file("深い file.txt", "alpha/nested")};
    source.tree["empty"] = {};
    destination.tree[""] = {dir("alpha"), file("root.txt")};
    destination.tree["alpha"] = {dir("nested")};
    destination.tree["alpha/nested"] = {};

    DirectoryCopyPlan plan;
    DirectoryCopyLimits limits;
    assert(plan_directory_copy(source, "root", "", destination, "root", true,
                               "", limits, plan).ok());
    assert(plan.destination_directories.size() == 1);
    assert(plan.destination_directories[0] == "empty");
    assert(plan.files.size() == 3);
    assert(plan.files[0].destination_relative_path == "alpha/a.txt");
    assert(plan.files[1].destination_relative_path == "alpha/nested/深い file.txt");
    assert(plan.files[2].destination_relative_path == "root (1).txt");
    assert(plan.skipped_entries == 1);

    DirectoryCopyPlan cancelled;
    assert(plan_directory_copy(source, "root", "", destination, "root", true,
                               "", limits, cancelled, cancel_now, nullptr).code ==
           ErrorCode::Cancelled);

    DirectoryCopyLimits shallow = limits;
    shallow.maximum_depth = 1;
    DirectoryCopyPlan too_deep;
    assert(!plan_directory_copy(source, "root", "", destination, "root", true,
                                "", shallow, too_deep).ok());

    DirectoryCopyLimits few_entries = limits;
    few_entries.maximum_entries = 2;
    DirectoryCopyPlan too_many;
    assert(!plan_directory_copy(source, "root", "", destination, "root", true,
                                "", few_entries, too_many).ok());

    DirectoryCopyLimits few_jobs = limits;
    few_jobs.maximum_file_jobs = 1;
    DirectoryCopyPlan too_many_jobs;
    assert(!plan_directory_copy(source, "root", "", destination, "root", true,
                                "", few_jobs, too_many_jobs).ok());

    DirectoryCopyPlan read_only;
    assert(plan_directory_copy(source, "root", "", destination, "root", false,
                               "", limits, read_only).code == ErrorCode::PermissionDenied);

    // A destination file cannot be silently replaced by a source directory.
    destination.tree[""] = {file("alpha")};
    DirectoryCopyPlan blocked;
    assert(!plan_directory_copy(source, "root", "", destination, "root", true,
                                "", limits, blocked).ok());

    // Provider paths must match the parent/name pair; traversal-like names fail closed.
    destination.tree[""] = {};
    source.tree[""] = {file("../escape")};
    DirectoryCopyPlan unsafe;
    assert(plan_directory_copy(source, "root", "", destination, "root", true,
                               "", limits, unsafe).ok());
    assert(unsafe.skipped_entries == 1);
    return 0;
}
