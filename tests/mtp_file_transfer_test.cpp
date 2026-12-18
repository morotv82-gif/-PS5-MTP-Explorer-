#include "mtp_explorer/mtp_file_transfer.hpp"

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
}
