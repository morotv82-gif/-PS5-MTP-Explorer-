#include "mtp_explorer/directory_copy_planner.hpp"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
using namespace mtp_explorer;

class TreeReader final : public FileReader {
public:
    explicit TreeReader(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}
    Status read(std::uint8_t* out, std::size_t cap, std::size_t& count) override {
        count = std::min(cap, bytes_.size() - offset_);
        if (count) std::memcpy(out, bytes_.data() + offset_, count);
        offset_ += count;
        return Status::success();
    }
private:
    std::vector<std::uint8_t> bytes_;
    std::size_t offset_{0};
};

class MemoryTreeProvider;
class TreeWriter final : public AtomicFileWriter {
public:
    explicit TreeWriter(MemoryTreeProvider& owner) : owner_(owner) {}
    Status begin(const std::string& path, std::uint64_t size, bool replace) override;
    Status write(const std::uint8_t* data, std::size_t size, std::size_t& written) override;
    Status commit() override;
    void abort() noexcept override;
    bool committed{false};
    bool aborted{false};
private:
    MemoryTreeProvider& owner_;
    std::string path_;
    bool replace_{false};
    std::vector<std::uint8_t> bytes;
};

class MemoryTreeProvider final : public FileSystemProvider {
public:
    std::map<std::string, std::vector<FileEntry>> dirs{{"", {}}};
    std::map<std::string, std::vector<std::uint8_t>> files;
    std::string fail_open_path;
    bool last_writer_aborted{false};

    static std::string parent_of(const std::string& path) {
        const auto slash = path.find_last_of('/');
        return slash == std::string::npos ? "" : path.substr(0, slash);
    }
    static std::string name_of(const std::string& path) {
        const auto slash = path.find_last_of('/');
        return slash == std::string::npos ? path : path.substr(slash + 1);
    }
    void add_dir(const std::string& path) {
        dirs[path] = {};
        FileEntry e{}; e.name=name_of(path); e.path=path; e.object_id=path;
        e.kind=EntryKind::Directory; e.readable=true;
        dirs[parent_of(path)].push_back(e);
    }
    void add_file(const std::string& path, std::vector<std::uint8_t> data) {
        files[path] = std::move(data);
        FileEntry e{}; e.name=name_of(path); e.path=path; e.object_id=path;
        e.kind=EntryKind::File; e.size_bytes=files[path].size();
        e.size_known=true; e.readable=true;
        dirs[parent_of(path)].push_back(e);
    }
    Status enumerate_roots(std::vector<StorageRoot>& roots) override {
        roots={{"root","Root",StorageKind::Internal,true}}; return Status::success();
    }
    Status list_directory(const std::string& root, const std::string& path,
                          std::vector<FileEntry>& entries) override {
        if (root!="root" || !dirs.count(path))
            return Status::failure(ErrorCode::InvalidArgument,"missing directory");
        entries=dirs[path]; return Status::success();
    }
    Status open_read(const std::string& root, const std::string& path,
                     std::unique_ptr<FileReader>& reader) override {
        if(root!="root" || path==fail_open_path || !files.count(path))
            return Status::failure(ErrorCode::IoError,"injected or missing source");
        reader=std::make_unique<TreeReader>(files[path]); return Status::success();
    }
    Status create_atomic_writer(const std::string& root,
                               std::unique_ptr<AtomicFileWriter>& writer) override {
        if(root!="root") return Status::failure(ErrorCode::InvalidArgument,"bad root");
        auto p=std::make_unique<TreeWriter>(*this);
        writer=std::move(p); return Status::success();
    }
    Status create_directory(const std::string& root,const std::string& path) override {
        if(root!="root") return Status::failure(ErrorCode::InvalidArgument,"bad root");
        if(dirs.count(path)) return Status::success();
        const auto parent=parent_of(path);
        if(!dirs.count(parent)) return Status::failure(ErrorCode::InvalidArgument,"missing parent");
        for(const auto& e:dirs[parent]) if(e.name==name_of(path))
            return Status::failure(ErrorCode::IoError,"destination is not a directory");
        add_dir(path); return Status::success();
    }
};
void TreeWriter::abort() noexcept { aborted=true; bytes.clear(); owner_.last_writer_aborted=true; }
Status TreeWriter::begin(const std::string& path,std::uint64_t size,bool replace) {
    if(size>100000000) return Status::failure(ErrorCode::InvalidArgument,"test size limit");
    path_=path; replace_=replace; bytes.clear(); bytes.reserve(static_cast<std::size_t>(size));
    return Status::success();
}
Status TreeWriter::write(const std::uint8_t* data,std::size_t size,std::size_t& written) {
    bytes.insert(bytes.end(),data,data+size); written=size; return Status::success();
}
Status TreeWriter::commit() {
    if(!replace_ && owner_.files.count(path_))
        return Status::failure(ErrorCode::IoError,"no-replace collision");
    if(!owner_.dirs.count(MemoryTreeProvider::parent_of(path_)))
        return Status::failure(ErrorCode::InvalidArgument,"missing destination parent");
    owner_.files[path_]=bytes;
    FileEntry e{}; e.name=MemoryTreeProvider::name_of(path_); e.path=path_;
    e.object_id=path_; e.kind=EntryKind::File; e.size_bytes=bytes.size();
    e.size_known=true; e.readable=true;
    auto& listing=owner_.dirs[MemoryTreeProvider::parent_of(path_)];
    auto it=std::find_if(listing.begin(),listing.end(),[&](const FileEntry& x){return x.name==e.name;});
    if(it==listing.end()) listing.push_back(e); else *it=e;
    committed=true; return Status::success();
}

struct CancelAfter { int calls{0}; int threshold{2}; };
static bool cancel_after(void* p) {
    auto& c=*static_cast<CancelAfter*>(p); return ++c.calls>=c.threshold;
}

int main() {
    MemoryTreeProvider source,destination;
    const std::vector<std::uint8_t> a={1,2,3,4};
    const std::vector<std::uint8_t> nested={9,8,7};
    source.add_dir("alpha"); source.add_dir("alpha/nested"); source.add_dir("empty");
    source.add_file("alpha/a.txt",a);
    source.add_file("alpha/zero.bin",{});
    source.add_file("alpha/nested/deep.txt",nested);
    source.add_file("root.txt",{5,6});
    destination.add_file("root.txt",{99});

    DirectoryCopyPlan plan; DirectoryCopyLimits limits;
    assert(plan_directory_copy(source,"root","",destination,
        "root",true,"",limits,plan).ok());
    assert(plan.destination_directories.size()==3);
    assert(plan.files.size()==4);
    auto root_job=std::find_if(plan.files.begin(),plan.files.end(),
        [](const DirectoryCopyFile& f){return f.source_relative_path=="root.txt";});
    assert(root_job!=plan.files.end());
    assert(root_job->destination_relative_path=="root (1).txt");

    const auto nested_job=std::find_if(plan.files.begin(),plan.files.end(),
        [](const DirectoryCopyFile& f){return f.source_relative_path=="alpha/nested/deep.txt";});
    assert(nested_job!=plan.files.end());
    FileCopyTaskContext mapped_task;
    assert(make_directory_copy_task_context(*nested_job,source,"root",destination,
        "root",true,mapped_task).ok());
    assert(mapped_task.source_relative_path=="alpha/nested/deep.txt");
    assert(mapped_task.source_entry.name=="deep.txt");
    assert(mapped_task.destination_directory=="alpha/nested");
    assert(mapped_task.conflict_policy==CopyConflictPolicy::Rename);
    assert(make_directory_copy_task_context(*nested_job,source,"root",destination,
        "root",false,mapped_task).code==ErrorCode::PermissionDenied);
    DirectoryCopyFile unsafe_mapping=*nested_job;
    unsafe_mapping.destination_relative_path="../escape";
    assert(!make_directory_copy_task_context(unsafe_mapping,source,"root",destination,
        "root",true,mapped_task).ok());
    DirectoryCopyFile mismatched_source=*nested_job;
    mismatched_source.source_entry.path="different/path.txt";
    assert(make_directory_copy_task_context(mismatched_source,source,"root",destination,
        "root",true,mapped_task).code==ErrorCode::ProtocolError);

    DirectoryCopyExecutionResult result;
    assert(execute_directory_copy_plan(source,"root",destination,"root",plan,result).ok());
    assert(result.completed_files==4 && result.created_directories==3 && !result.partial);
    assert(destination.dirs.count("alpha/nested")==1);
    assert(destination.dirs.count("empty")==1);
    assert(destination.files["alpha/a.txt"]==a);
    assert(destination.files.count("alpha/zero.bin")==1);
    assert(destination.files["alpha/zero.bin"].empty());
    assert(destination.files["alpha/nested/deep.txt"]==nested);
    assert(destination.files["root.txt"]==std::vector<std::uint8_t>({99}));
    assert(destination.files["root (1).txt"]==std::vector<std::uint8_t>({5,6}));

    MemoryTreeProvider failing_source, failing_destination;
    failing_source.add_file("a.txt",{1,2});
    failing_source.add_file("z.txt",{3,4});
    failing_source.fail_open_path="z.txt";
    DirectoryCopyPlan fail_plan;
    assert(plan_directory_copy(failing_source,"root","",failing_destination,
        "root",true,"",limits,fail_plan).ok());
    DirectoryCopyExecutionResult fail_result;
    const Status failed=execute_directory_copy_plan(failing_source,"root",failing_destination,
        "root",fail_plan,fail_result);
    assert(!failed.ok() && fail_result.completed_files==1 && fail_result.partial);
    assert(fail_result.failed_path=="z.txt");
    assert(failing_destination.files.count("a.txt")==1);

    MemoryTreeProvider cancel_source,cancel_destination;
    cancel_source.add_file("large.bin",std::vector<std::uint8_t>(50000,0x5a));
    DirectoryCopyPlan cancel_plan;
    assert(plan_directory_copy(cancel_source,"root","",cancel_destination,
        "root",true,"",limits,cancel_plan).ok());
    CancelAfter cancel;
    DirectoryCopyExecutionResult cancel_result;
    const Status cancelled=execute_directory_copy_plan(cancel_source,"root",cancel_destination,
        "root",cancel_plan,cancel_result,cancel_after,&cancel);
    assert(cancelled.code==ErrorCode::Cancelled);
    assert(cancel_result.completed_files==0);
    assert(cancel_destination.files.count("large.bin")==0);
    assert(cancel_destination.last_writer_aborted);

    // Cancellation after one directory has been created must expose the
    // partial filesystem mutation rather than claiming that nothing happened.
    DirectoryCopyPlan directory_cancel_plan;
    directory_cancel_plan.destination_directories={"first","second"};
    CancelAfter directory_cancel; directory_cancel.threshold=2;
    DirectoryCopyExecutionResult directory_cancel_result;
    const Status directory_cancelled=execute_directory_copy_plan(
        cancel_source,"root",cancel_destination,"root",directory_cancel_plan,
        directory_cancel_result,cancel_after,&directory_cancel);
    assert(directory_cancelled.code==ErrorCode::Cancelled);
    assert(directory_cancel_result.created_directories==1);
    assert(directory_cancel_result.partial);
    assert(cancel_destination.dirs.count("first")==1);
    assert(cancel_destination.dirs.count("second")==0);
    return 0;
}
