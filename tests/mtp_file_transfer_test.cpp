#include "mtp_explorer/mtp_file_transfer.hpp"
#include "mtp_explorer/transfer_manager.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

using namespace mtp_explorer;

struct Usb {
    std::vector<std::uint8_t> in, out;
    std::size_t offset{0};
};
static Status write_usb(void* p, const std::uint8_t* data, std::size_t size,
                        std::size_t& done) {
    auto& u=*static_cast<Usb*>(p); done=std::min<std::size_t>(size,11);
    u.out.insert(u.out.end(),data,data+done); return Status::success();
}
static Status read_usb(void* p, std::uint8_t* data, std::size_t size,
                       std::size_t& done) {
    auto& u=*static_cast<Usb*>(p);
    if(u.offset==u.in.size()){done=0;return Status::failure(ErrorCode::IoError,"eof");}
    done=std::min<std::size_t>({size,9,u.in.size()-u.offset});
    std::copy_n(u.in.data()+u.offset,done,data);u.offset+=done;return Status::success();
}
static void response(Usb& u,std::uint32_t tx) {
    const std::array<std::uint8_t,12> h{12,0,0,0,3,0,1,0x20,
        static_cast<std::uint8_t>(tx),static_cast<std::uint8_t>(tx>>8),
        static_cast<std::uint8_t>(tx>>16),static_cast<std::uint8_t>(tx>>24)};
    u.in.insert(u.in.end(),h.begin(),h.end());
}
static void object_data(Usb& u,std::uint32_t tx,const std::vector<std::uint8_t>& bytes) {
    const auto n=static_cast<std::uint32_t>(12+bytes.size());
    const std::array<std::uint8_t,12> h{
        static_cast<std::uint8_t>(n),static_cast<std::uint8_t>(n>>8),
        static_cast<std::uint8_t>(n>>16),static_cast<std::uint8_t>(n>>24),
        2,0,9,0x10,static_cast<std::uint8_t>(tx),static_cast<std::uint8_t>(tx>>8),
        static_cast<std::uint8_t>(tx>>16),static_cast<std::uint8_t>(tx>>24)};
    u.in.insert(u.in.end(),h.begin(),h.end());u.in.insert(u.in.end(),bytes.begin(),bytes.end());
}
static void response_code(Usb& u,std::uint32_t tx,std::uint16_t code) {
    const std::array<std::uint8_t,12> h{12,0,0,0,3,0,
        static_cast<std::uint8_t>(code),static_cast<std::uint8_t>(code>>8),
        static_cast<std::uint8_t>(tx),static_cast<std::uint8_t>(tx>>8),
        static_cast<std::uint8_t>(tx>>16),static_cast<std::uint8_t>(tx>>24)};
    u.in.insert(u.in.end(),h.begin(),h.end());
}
static void response_params(Usb& u,std::uint32_t tx,
                            const std::vector<std::uint32_t>& params) {
    const auto n=static_cast<std::uint32_t>(12+params.size()*4);
    const std::array<std::uint8_t,12> h{
        static_cast<std::uint8_t>(n),static_cast<std::uint8_t>(n>>8),
        static_cast<std::uint8_t>(n>>16),static_cast<std::uint8_t>(n>>24),
        3,0,1,0x20,static_cast<std::uint8_t>(tx),static_cast<std::uint8_t>(tx>>8),
        static_cast<std::uint8_t>(tx>>16),static_cast<std::uint8_t>(tx>>24)};
    u.in.insert(u.in.end(),h.begin(),h.end());
    for(const auto v:params) for(unsigned i=0;i<4;++i)
        u.in.push_back(static_cast<std::uint8_t>(v>>(8*i)));
}
class Reader final : public FileReader {
public:
    explicit Reader(std::vector<std::uint8_t> data):bytes(std::move(data)){}
    Status read(std::uint8_t* p,std::size_t n,std::size_t& done) override {
        done=std::min(n,bytes.size()-offset);
        std::copy_n(bytes.data()+offset,done,p);offset+=done;return Status::success();
    }
    std::vector<std::uint8_t> bytes;std::size_t offset{0};
};
class Writer final : public AtomicFileWriter {
public:
    Status begin(const std::string& p,std::uint64_t n,bool) override {
        path=p;expected=n;begun=true;return Status::success();
    }
    Status write(const std::uint8_t* p,std::size_t n,std::size_t& done) override {
        done=std::min<std::size_t>(n,13);temp.insert(temp.end(),p,p+done);return Status::success();
    }
    Status commit() override {committed=true;return Status::success();}
    void abort() noexcept override {aborted=true;temp.clear();}
    std::string path;std::uint64_t expected{0};bool begun{false},committed{false},aborted{false};
    std::vector<std::uint8_t> temp;
};

int main(){
    const std::vector<std::uint8_t> bytes(35000,0x4a);
    Usb usb;response(usb,0);object_data(usb,1,bytes);response(usb,1);
    MtpSession session({&usb,write_usb,read_usb});
    assert(session.open().ok());
    Writer writer;
    assert(download_mtp_object(session,0x55,writer,"backup/movie.bin",bytes.size(),false).ok());
    assert(writer.begun&&writer.committed&&!writer.aborted);
    assert(writer.temp==bytes&&writer.path=="backup/movie.bin");

    Usb mismatch;response(mismatch,0);object_data(mismatch,1,bytes);response(mismatch,1);
    MtpSession mismatch_session({&mismatch,write_usb,read_usb});
    assert(mismatch_session.open().ok());
    Writer mismatch_writer;
    auto result=download_mtp_object(mismatch_session,0x55,mismatch_writer,
                                    "backup/movie.bin",bytes.size()-1,false);
    assert(!result.ok());
    assert(mismatch_writer.aborted&&!mismatch_writer.committed);

    Usb invalid;response(invalid,0);
    MtpSession invalid_session({&invalid,write_usb,read_usb});
    assert(invalid_session.open().ok());
    Writer invalid_writer;
    result=download_mtp_object(invalid_session,0x55,invalid_writer,
                               "../outside",bytes.size(),false);
    assert(result.code==ErrorCode::InvalidArgument&&!invalid_writer.begun);

    // TransferManager also drives the real MTP download adapter, including
    // atomic destination commit and byte-progress accounting.
    Usb managed_usb;response(managed_usb,0);object_data(managed_usb,1,bytes);response(managed_usb,1);
    MtpSession managed_session({&managed_usb,write_usb,read_usb});
    assert(managed_session.open().ok());
    Writer managed_writer;
    MtpDownloadTaskContext managed_task{&managed_session,0x55,&managed_writer,
                                        "backup/managed.bin",bytes.size(),false};
    struct Clock { std::uint64_t now{900}; } clock;
    auto tick=[](void* p)->std::uint64_t{return ++static_cast<Clock*>(p)->now;};
    TransferManager manager(tick,&clock);
    TransferId managed_id=0,executed_id=0;
    assert(manager.enqueue("mtp:/movie.bin","ps5:/backup/managed.bin",bytes.size(),
                           execute_mtp_download_task,&managed_task,managed_id).ok());
    const Status managed_result = manager.run_next(executed_id);
    assert(managed_result.ok() && managed_result.side_effect_committed);
    assert(executed_id==managed_id);
    assert(manager.queue().find(managed_id)->job.state()==TransferState::Completed);
    assert(manager.queue().find(managed_id)->job.transferred_bytes()==bytes.size());
    assert(managed_writer.committed && !managed_writer.aborted);
    assert(managed_writer.temp==bytes);
    assert(managed_writer.committed&&!managed_writer.aborted);
    assert(managed_writer.temp==bytes);

    // Uploads must verify the source ends exactly at its declared size.
    // An oversized source is detected after SendObject has already published
    // the remote object, and therefore returns a committed warning.
    const std::vector<std::uint8_t> upload_bytes{1,2,3,4,5};
    MtpObjectInfoUpload upload{"upload.bin",upload_bytes.size(),0x10001,0,kMtpFormatUndefined};
    Usb exact_usb;response(exact_usb,0);response_params(exact_usb,1,{0x10001,0,0x77});response(exact_usb,2);
    MtpSession exact_session({&exact_usb,write_usb,read_usb});
    assert(exact_session.open().ok());
    Reader exact_reader(upload_bytes);std::uint32_t exact_handle=0;
    const Status exact_result=upload_file_to_mtp(exact_session,exact_reader,upload,exact_handle);
    assert(exact_result.ok()&&exact_result.side_effect_committed);
    assert(exact_result.code==ErrorCode::None&&exact_handle==0x77);
    assert(exact_reader.offset==upload_bytes.size());

    Usb extra_usb;response(extra_usb,0);response_params(extra_usb,1,{0x10001,0,0x78});response(extra_usb,2);
    MtpSession extra_session({&extra_usb,write_usb,read_usb});
    assert(extra_session.open().ok());
    Reader extra_reader({1,2,3,4,5,6});std::uint32_t extra_handle=0;
    const Status extra_result=upload_file_to_mtp(extra_session,extra_reader,upload,extra_handle);
    assert(extra_result.ok()&&extra_result.side_effect_committed);
    assert(extra_result.code==ErrorCode::CompletedWithWarning);
    assert(extra_handle==0x78&&extra_reader.offset==upload_bytes.size()+1);

    // SendObjectInfo can publish a placeholder before SendObject is rejected.
    // Keep its returned handle and expose the committed side effect on failure.
    Usb partial_usb;response(partial_usb,0);
    response_params(partial_usb,1,{0x10001,0,0x79});
    response_code(partial_usb,2,0x2005); // DeviceBusy / SendObject rejected
    MtpSession partial_session({&partial_usb,write_usb,read_usb});
    assert(partial_session.open().ok());
    Reader partial_reader(upload_bytes);std::uint32_t partial_handle=0;
    const Status partial_result=upload_file_to_mtp(partial_session,partial_reader,
                                                   upload,partial_handle);
    assert(!partial_result.ok());
    assert(partial_result.side_effect_committed);
    assert(partial_handle==0x79);
    assert(partial_reader.offset==upload_bytes.size());
}
