#include "mtp_explorer/file_browser_model.hpp"
#include "mtp_explorer/mtp_wire_file_system_provider.hpp"
#include "mtp_explorer/mtp_object_info_upload.hpp"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <memory>
#include <limits>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>

using namespace mtp_explorer;

class MemoryWriter final : public AtomicFileWriter {
public:
    Status begin(const std::string&, std::uint64_t size, bool) override {
        expected = size; begun = true; return Status::success();
    }
    Status write(const std::uint8_t* data, std::size_t size,
                 std::size_t& written) override {
        bytes.insert(bytes.end(), data, data + size);
        written = size; return Status::success();
    }
    Status commit() override { committed = true; return Status::success(); }
    void abort() noexcept override { aborted = true; bytes.clear(); }
    std::vector<std::uint8_t> bytes;
    std::uint64_t expected{0};
    bool begun{false}, committed{false}, aborted{false};
};

class MemoryReader final : public FileReader {
public:
    explicit MemoryReader(const std::vector<std::uint8_t>& data) : data_(data) {}
    Status read(std::uint8_t* output, std::size_t capacity,
                std::size_t& bytes_read) override {
        const std::size_t remaining = data_.size() - offset_;
        bytes_read = remaining < capacity ? remaining : capacity;
        for (std::size_t i = 0; i < bytes_read; ++i) output[i] = data_[offset_ + i];
        offset_ += bytes_read;
        return Status::success();
    }
private:
    const std::vector<std::uint8_t>& data_;
    std::size_t offset_{0};
};

struct ProgressState {
    std::uint64_t transferred{0};
    std::uint64_t total{0};
    std::size_t calls{0};
};
static void record_progress(void* opaque, std::uint64_t transferred,
                            std::uint64_t total) {
    auto& state = *static_cast<ProgressState*>(opaque);
    state.transferred = transferred;
    state.total = total;
    ++state.calls;
}

struct FakeWire {
    uint8_t input[4096]{};
    size_t input_size{0}, input_offset{0}, max_chunk{2};
    uint8_t output[4096]{};
    size_t output_size{0};
    size_t fail_after_output{std::numeric_limits<size_t>::max()};
};
static void append(FakeWire& f,const uint8_t* p,size_t n) {
    assert(f.input_size+n<=sizeof(f.input));
    for(size_t i=0;i<n;++i)f.input[f.input_size++]=p[i];
}
static void container(FakeWire& f,uint32_t length,MtpContainerType type,uint16_t code,uint32_t tx) {
    uint8_t h[kMtpContainerHeaderSize]{};
    assert(encode_mtp_container_header({length,type,code,tx},h,sizeof(h),UINT32_MAX));
    append(f,h,sizeof(h));
}
static void response_code(FakeWire& f,uint32_t tx,uint16_t code){container(f,12,MtpContainerType::Response,code,tx);}
static void response(FakeWire& f,uint32_t tx){response_code(f,tx,0x2001);}
static void response_params(FakeWire& f,uint32_t tx,const uint32_t* params,size_t count){
    assert(count<=5);
    container(f,static_cast<uint32_t>(12+count*4),MtpContainerType::Response,0x2001,tx);
    for(size_t i=0;i<count;++i){const uint32_t v=params[i];const uint8_t value[4]={static_cast<uint8_t>(v),static_cast<uint8_t>(v>>8),static_cast<uint8_t>(v>>16),static_cast<uint8_t>(v>>24)};append(f,value,4);}
}
static void data(FakeWire& f,uint16_t op,uint32_t tx,const uint8_t* p,size_t n){
    container(f,static_cast<uint32_t>(12+n),MtpContainerType::Data,op,tx);append(f,p,n);
}
static int read_wire(void* c,uint8_t* out,uint32_t cap,uint32_t* actual){
    auto& f=*static_cast<FakeWire*>(c);size_t n=f.input_size-f.input_offset;
    if(n>cap)n=cap;if(n>f.max_chunk)n=f.max_chunk;
    for(size_t i=0;i<n;++i)out[i]=f.input[f.input_offset+i];
    f.input_offset+=n;*actual=static_cast<uint32_t>(n);return 0;
}
static int write_wire(void* c,const uint8_t* data,uint32_t n,uint32_t* actual){
    auto& f=*static_cast<FakeWire*>(c);
    if (f.output_size >= f.fail_after_output) return 5;
    size_t allowed = n < f.max_chunk ? n : f.max_chunk;
    if (f.output_size + allowed > f.fail_after_output)
        allowed = f.fail_after_output - f.output_size;
    if (allowed == 0 || f.output_size + allowed > sizeof(f.output)) return 5;
    for(size_t i=0;i<allowed;++i)f.output[f.output_size+i]=data[i];
    f.output_size+=allowed;*actual=static_cast<uint32_t>(allowed);return 0;
}
static void u16(uint8_t* p,uint16_t v){p[0]=static_cast<uint8_t>(v);p[1]=static_cast<uint8_t>(v>>8);}
static void u32(uint8_t* p,uint32_t v){u16(p,static_cast<uint16_t>(v));u16(p+2,static_cast<uint16_t>(v>>16));}
static size_t mtp_string(uint8_t* p,const char* value){
    const size_t n=std::strlen(value);p[0]=static_cast<uint8_t>(n+1);
    for(size_t i=0;i<n;++i){p[1+i*2]=static_cast<uint8_t>(value[i]);p[2+i*2]=0;}
    p[1+n*2]=0;p[2+n*2]=0;return 3+n*2;
}
static size_t device_info_dataset(uint8_t* p,const char* serial){
    size_t offset=0;
    u16(p+offset,100);offset+=2;
    u32(p+offset,0);offset+=4;
    u16(p+offset,100);offset+=2;
    offset+=mtp_string(p+offset,"");
    u16(p+offset,0);offset+=2;
    for(size_t i=0;i<5;++i){u32(p+offset,0);offset+=4;}
    offset+=mtp_string(p+offset,"Test Manufacturer");
    offset+=mtp_string(p+offset,"Test Phone");
    offset+=mtp_string(p+offset,"1.0");
    offset+=mtp_string(p+offset,serial);
    return offset;
}
static size_t object_info(uint8_t* p,bool folder,const char* name){
    for(size_t i=0;i<52;++i)p[i]=0;
    u32(p,0x11223344u);u16(p+4,folder?0x3001:0x3000);
    u32(p+8,folder?0:4);u32(p+38,kMtpWireRootParent);u16(p+42,folder?1:0);
    size_t n=52;n+=mtp_string(p+n,name);n+=mtp_string(p+n,"");
    n+=mtp_string(p+n,"");n+=mtp_string(p+n,"");return n;
}
int main(){
    FakeWire fake{};
    const uint8_t storage_ids[]={1,0,0,0,0x44,0x33,0x22,0x11};
    const uint8_t storage_info[]={3,0,2,0,2,0,0,0x10,0,0,0,0,0,0,0x08,0,0,0,0,0,0,0,0x34,0x12,0,0,0,0};
    const uint8_t root_handles[]={2,0,0,0,7,0,0,0,8,0,0,0};
    const uint8_t empty_handles[]={0,0,0,0};
    uint8_t folder[128]{},file[128]{};
    const size_t folder_n=object_info(folder,true,"Games");
    const size_t file_n=object_info(file,false,"save.dat");

    response(fake,0);
    data(fake,0x1004,1,storage_ids,sizeof(storage_ids));response(fake,1);
    data(fake,0x1005,2,storage_info,sizeof(storage_info));response(fake,2);
    data(fake,0x1005,3,storage_info,sizeof(storage_info));response(fake,3);
    data(fake,0x1007,4,root_handles,sizeof(root_handles));response(fake,4);
    data(fake,0x1008,5,folder,folder_n);response(fake,5);
    data(fake,0x1008,6,file,file_n);response(fake,6);
    data(fake,0x1005,7,storage_info,sizeof(storage_info));response(fake,7);
    data(fake,0x1007,8,root_handles,sizeof(root_handles));response(fake,8);
    data(fake,0x1008,9,folder,folder_n);response(fake,9);
    data(fake,0x1008,10,folder,folder_n);response(fake,10);
    data(fake,0x1007,11,empty_handles,sizeof(empty_handles));response(fake,11);
    data(fake,0x1005,12,storage_info,sizeof(storage_info));response(fake,12);
    data(fake,0x1007,13,root_handles,sizeof(root_handles));response(fake,13);
    data(fake,0x1008,14,folder,folder_n);response(fake,14);
    data(fake,0x1008,15,file,file_n);response(fake,15);
    data(fake,0x1005,16,storage_info,sizeof(storage_info));response(fake,16);
    data(fake,0x1007,17,root_handles,sizeof(root_handles));response(fake,17);
    data(fake,0x1008,18,folder,folder_n);response(fake,18);
    data(fake,0x1008,19,file,file_n);response(fake,19);
    const uint8_t file_payload[]={'D','A','T','A'};
    data(fake,0x1009,20,file_payload,sizeof(file_payload));response(fake,20);
    uint8_t device_info_data[256]{};
    const size_t device_info_size=device_info_dataset(device_info_data,"SERIAL-A");
    data(fake,0x1001,21,device_info_data,device_info_size);response(fake,21);
    data(fake,0x1005,22,storage_info,sizeof(storage_info));response(fake,22);
    data(fake,0x1007,23,root_handles,sizeof(root_handles));response(fake,23);
    data(fake,0x1008,24,folder,folder_n);response(fake,24);
    data(fake,0x1008,25,file,file_n);response(fake,25);
    const uint32_t send_info_params[]={0x11223344u,kMtpWireRootParent,9u};
    response_params(fake,26,send_info_params,3);
    response(fake,27);
    // A second upload is rejected by the device after its payload is sent.
    // The provider must issue DeleteObject before returning the failure.
    data(fake,0x1005,28,storage_info,sizeof(storage_info));response(fake,28);
    data(fake,0x1007,29,root_handles,sizeof(root_handles));response(fake,29);
    data(fake,0x1008,30,folder,folder_n);response(fake,30);
    data(fake,0x1008,31,file,file_n);response(fake,31);
    const uint32_t failed_send_info_params[]={0x11223344u,kMtpWireRootParent,10u};
    response_params(fake,32,failed_send_info_params,3);
    response_code(fake,33,0x2009);
    response(fake,34); // DeleteObject cleanup
    data(fake,0x1005,35,storage_info,sizeof(storage_info));response(fake,35);
    data(fake,0x1007,36,root_handles,sizeof(root_handles));response(fake,36);
    data(fake,0x1008,37,folder,folder_n);response(fake,37);
    data(fake,0x1008,38,file,file_n);response(fake,38);
    const uint32_t interrupted_send_info_params[]={0x11223344u,kMtpWireRootParent,11u};
    response_params(fake,39,interrupted_send_info_params,3);


    MtpWireSession session{};
    mtp_wire_session_init(&session,{&fake,write_wire,read_wire});
    assert(mtp_wire_session_open(&session).ok());
    uint32_t storage_buffer[4]{},handle_buffer[32]{};
    uint8_t dataset_buffer[1024]{};
    MtpWireBrowser low_level{};
    assert(mtp_wire_browser_init(&low_level,&session,storage_buffer,4,handle_buffer,32,
                                 dataset_buffer,sizeof(dataset_buffer)).ok());
    char active_journal_directory_template[] = "/tmp/mtp-active-journal-XXXXXX";
    char* active_journal_directory = ::mkdtemp(active_journal_directory_template);
    assert(active_journal_directory != nullptr);
    const int active_journal_directory_fd =
        ::open(active_journal_directory, O_RDONLY | O_DIRECTORY);
    assert(active_journal_directory_fd >= 0);
    PendingUploadJournal active_journal(active_journal_directory_fd);
    assert(active_journal.available());
    MtpWireFileSystemProvider provider(low_level, &active_journal, true);
    FileBrowserModel model;

    const Status roots_status=model.load_roots(provider);
    if(!roots_status.ok()) std::fprintf(stderr, "load_roots error=%d: %s\\n", static_cast<int>(roots_status.code), roots_status.message.c_str());
    assert(roots_status.ok());
    assert(model.roots().size()==1);
    assert(model.roots()[0].id=="287454020");
    assert(model.roots()[0].writable);
    assert(model.roots()[0].display_name=="MTP Storage 287454020");
    assert(model.open_root(provider,"287454020").ok());
    assert(model.entries().size()==2);
    assert(model.entries()[0].name=="Games");
    assert(model.entries()[0].kind==EntryKind::Directory);
    assert(model.entries()[1].name=="save.dat");
    assert(model.entries()[1].size_known && model.entries()[1].size_bytes==4);

    const Status entered_status=model.enter_selected_directory(provider);
    if(!entered_status.ok()) std::fprintf(stderr, "enter_directory error=%d: %s\\n", static_cast<int>(entered_status.code), entered_status.message.c_str());
    assert(entered_status.ok());
    assert(model.current_path()=="Games");
    assert(model.entries().empty());
    assert(model.go_up(provider).ok());
    assert(model.current_path().empty());
    assert(model.selected_entry()!=nullptr && model.selected_entry()->object_id=="7");

    std::unique_ptr<FileReader> file_reader;
    assert(provider.open_read("287454020","save.dat",file_reader).ok());
    MemoryWriter destination;
    assert(copy_stream(*file_reader,destination,"save.dat",4,false).ok());
    assert(destination.begun && destination.committed && !destination.aborted);
    assert(destination.expected==4 && destination.bytes.size()==4);
    assert(destination.bytes[0]=='D' && destination.bytes[1]=='A' &&
           destination.bytes[2]=='T' && destination.bytes[3]=='A');
    file_reader.reset();

    // The wire-provider upload writer stages data locally before the MTP
    // transaction. Invalid paths are rejected before any remote object is created.
    std::unique_ptr<AtomicFileWriter> upload_writer;
    assert(provider.create_atomic_writer("287454020", upload_writer).ok());
    assert(upload_writer != nullptr);
    assert(upload_writer->begin("../escape.bin", 4, false).code == ErrorCode::InvalidArgument);
    assert(upload_writer->begin("too-large.bin", std::numeric_limits<std::uint64_t>::max(),
                                false).code == ErrorCode::InvalidArgument);
    const std::vector<std::uint8_t> upload_bytes = {'U','P','L','D'};
    MemoryReader upload_source(upload_bytes);
    ProgressState upload_progress{};
    assert(copy_stream(upload_source, *upload_writer, "upload.bin", upload_bytes.size(),
                       false, nullptr, nullptr, record_progress, &upload_progress).ok());
    assert(upload_progress.calls >= 2);
    assert(upload_progress.transferred == upload_bytes.size());
    assert(upload_progress.total == upload_bytes.size());
    PendingUploadJournalEntry completed_record{};
    bool completed_record_found = false;
    assert(active_journal.load(completed_record, completed_record_found).ok());
    assert(completed_record_found);
    assert(completed_record.state == PendingUploadJournalState::Cleared);

    std::unique_ptr<AtomicFileWriter> rejected_upload_writer;
    assert(provider.create_atomic_writer("287454020", rejected_upload_writer).ok());
    MemoryReader rejected_upload_source(upload_bytes);
    const Status rejected_upload = copy_stream(
        rejected_upload_source, *rejected_upload_writer, "rejected.bin",
        upload_bytes.size(), false);
    assert(!rejected_upload.ok());
    assert(rejected_upload.code == ErrorCode::ProtocolError);

    // Simulate a disconnect after SendObjectInfo and two payload bytes. The
    // journal keeps the pending record, but a recreated provider must discard
    // its handle and require manual review rather than deleting after reconnect.
    std::unique_ptr<AtomicFileWriter> interrupted_writer;
    assert(provider.create_atomic_writer("287454020", interrupted_writer).ok());
    MtpObjectInfoUpload interrupted_info{};
    interrupted_info.filename = "disconnect.bin";
    interrupted_info.size_bytes = upload_bytes.size();
    interrupted_info.storage_id = 0x11223344u;
    interrupted_info.parent_object = kMtpWireRootParent;
    std::vector<std::uint8_t> interrupted_dataset;
    assert(build_mtp_object_info_dataset(interrupted_info, interrupted_dataset).ok());
    const size_t output_before_interrupted_upload = fake.output_size;
    fake.fail_after_output = output_before_interrupted_upload +
        130 + interrupted_dataset.size();
    MemoryReader interrupted_source(upload_bytes);
    const Status interrupted_status = copy_stream(
        interrupted_source, *interrupted_writer, "disconnect.bin",
        upload_bytes.size(), false);
    assert(!interrupted_status.ok());
    assert(interrupted_status.code == ErrorCode::IoError);
    assert(session.poisoned);
    PendingUploadJournalEntry interrupted_record{};
    bool interrupted_record_found = false;
    assert(active_journal.load(interrupted_record, interrupted_record_found).ok());
    assert(interrupted_record_found);
    assert(interrupted_record.state == PendingUploadJournalState::Pending);
    assert(interrupted_record.storage_id == 0x11223344u);
    assert(interrupted_record.object_handle == 11u);
    assert(interrupted_record.device_serial == "SERIAL-A");

    // Reinitialize the transport/session in place. A recovered object handle
    // is never reused: the user must inspect the destination and acknowledge.
    mtp_wire_session_transport_lost(&session);
    FakeWire reconnected_fake{};
    response(reconnected_fake,0); // OpenSession
    data(reconnected_fake,0x1004,1,storage_ids,sizeof(storage_ids));
    response(reconnected_fake,1);
    data(reconnected_fake,0x1005,2,storage_info,sizeof(storage_info));
    response(reconnected_fake,2);
    // A later upload receives a malformed SendObjectInfo tuple. The provider
    // must reject it before sending any object payload.
    data(reconnected_fake,0x1005,3,storage_info,sizeof(storage_info));response(reconnected_fake,3);
    data(reconnected_fake,0x1007,4,root_handles,sizeof(root_handles));response(reconnected_fake,4);
    data(reconnected_fake,0x1008,5,folder,folder_n);response(reconnected_fake,5);
    data(reconnected_fake,0x1008,6,file,file_n);response(reconnected_fake,6);
    const uint32_t mismatched_send_info_params[]={0x11223344u,7u,12u};
    response_params(reconnected_fake,7,mismatched_send_info_params,3);
    response(reconnected_fake,8); // CloseSession
    mtp_wire_session_init(&session,{&reconnected_fake,write_wire,read_wire});
    assert(mtp_wire_session_open(&session).ok());
    assert(provider.has_pending_upload_cleanup());
    provider.reset_device_identity_cache();
    assert(provider.pending_upload_intent_unresolved());
    assert(provider.pending_cleanup_confirmation_required());
    std::vector<StorageRoot> recovered_roots;
    assert(provider.enumerate_roots(recovered_roots).ok());
    assert(recovered_roots.size()==1);
    assert(recovered_roots[0].id=="287454020");
    assert(provider.has_pending_upload_cleanup());
    assert(provider.pending_cleanup_confirmation_required());
    assert(provider.pending_upload_device_serial()=="SERIAL-A");
    assert(provider.current_device_serial().empty());
    assert(provider.pending_upload_intent_unresolved());
    std::fprintf(stderr, "after reconnect enumerate output=%zu unresolved=%d pending=%d\\n",
        reconnected_fake.output_size, provider.pending_upload_intent_unresolved() ? 1 : 0,
        provider.has_pending_upload_cleanup() ? 1 : 0);
    assert(provider.acknowledge_pending_upload_intent_reviewed().ok());
    std::fprintf(stderr, "after acknowledge output=%zu unresolved=%d pending=%d\\n",
        reconnected_fake.output_size, provider.pending_upload_intent_unresolved() ? 1 : 0,
        provider.has_pending_upload_cleanup() ? 1 : 0);
    assert(!provider.has_pending_upload_cleanup());
    PendingUploadJournalEntry cleaned_record{};
    bool cleaned_record_found = false;
    assert(active_journal.load(cleaned_record, cleaned_record_found).ok());
    assert(cleaned_record_found);
    assert(cleaned_record.state == PendingUploadJournalState::Cleared);

    std::unique_ptr<AtomicFileWriter> mismatched_writer;
    assert(provider.create_atomic_writer("287454020",mismatched_writer).ok());
    std::fprintf(stderr, "after create writer output=%zu\\n", reconnected_fake.output_size);
    MemoryReader mismatched_source(upload_bytes);
    const Status mismatched_status=copy_stream(
        mismatched_source,*mismatched_writer,"bad-parent.bin",upload_bytes.size(),false);
    assert(!mismatched_status.ok());
    assert(mismatched_status.code==ErrorCode::ProtocolError);
    PendingUploadJournalEntry malformed_intent_record{};
    bool malformed_intent_found = false;
    assert(active_journal.load(malformed_intent_record, malformed_intent_found).ok());
    assert(malformed_intent_found);
    std::fprintf(stderr, "mismatched upload: %s; journal state=%u; unresolved=%d\\n",
        mismatched_status.message.c_str(),
        static_cast<unsigned>(malformed_intent_record.state),
        provider.pending_upload_intent_unresolved() ? 1 : 0);
    for (size_t offset = 0; offset + 12 <= reconnected_fake.output_size;) {
        const uint32_t length = static_cast<uint32_t>(reconnected_fake.output[offset]) |
            (static_cast<uint32_t>(reconnected_fake.output[offset + 1]) << 8) |
            (static_cast<uint32_t>(reconnected_fake.output[offset + 2]) << 16) |
            (static_cast<uint32_t>(reconnected_fake.output[offset + 3]) << 24);
        if (length < 12 || length > reconnected_fake.output_size - offset) break;
        const uint16_t code = static_cast<uint16_t>(reconnected_fake.output[offset + 6]) |
            (static_cast<uint16_t>(reconnected_fake.output[offset + 7]) << 8);
        const uint32_t tx = static_cast<uint32_t>(reconnected_fake.output[offset + 8]) |
            (static_cast<uint32_t>(reconnected_fake.output[offset + 9]) << 8) |
            (static_cast<uint32_t>(reconnected_fake.output[offset + 10]) << 16) |
            (static_cast<uint32_t>(reconnected_fake.output[offset + 11]) << 24);
        std::fprintf(stderr, "MTP OUT code=%04x tx=%u len=%u\\n", code, tx, length);
        offset += length;
    }
    assert(malformed_intent_record.state == PendingUploadJournalState::Intent);
    bool mismatched_payload_seen=false;
    for(size_t i=0;i+upload_bytes.size()<=reconnected_fake.output_size;++i) {
        if(std::memcmp(reconnected_fake.output+i,upload_bytes.data(),upload_bytes.size())==0) {
            mismatched_payload_seen=true; break;
        }
    }
    assert(!mismatched_payload_seen);
    // The malformed SendObjectInfo tuple leaves a durable intent without a
    // trustworthy handle. The fake device has no created object, so simulate
    // the required manual review acknowledgement before continuing this test.
    assert(provider.pending_upload_intent_unresolved());
    assert(provider.acknowledge_pending_upload_intent_reviewed().ok());
    assert(mtp_wire_session_close(&session).ok());
    assert(reconnected_fake.input_offset==reconnected_fake.input_size);

    // If an existing object's metadata cannot be read, refuse to upload rather
    // than assuming the destination filename is free.
    FakeWire ambiguous_destination{};
    response(ambiguous_destination,0);
    data(ambiguous_destination,0x1005,1,storage_info,sizeof(storage_info));
    response(ambiguous_destination,1);
    data(ambiguous_destination,0x1007,2,root_handles,sizeof(root_handles));
    response(ambiguous_destination,2);
    const uint8_t malformed_existing_info[]={0,0,0,0};
    data(ambiguous_destination,0x1008,3,malformed_existing_info,
         sizeof(malformed_existing_info));
    response(ambiguous_destination,3);
    response(ambiguous_destination,4);
    mtp_wire_session_init(&session,{&ambiguous_destination,write_wire,read_wire});
    assert(mtp_wire_session_open(&session).ok());
    std::unique_ptr<AtomicFileWriter> ambiguous_writer;
    assert(provider.create_atomic_writer("287454020", ambiguous_writer).ok());
    MemoryReader ambiguous_source(upload_bytes);
    const Status ambiguous_result = copy_stream(
        ambiguous_source, *ambiguous_writer, "possibly-existing.bin",
        upload_bytes.size(), false);
    assert(!ambiguous_result.ok());
    assert(ambiguous_result.code == ErrorCode::ProtocolError);
    bool send_object_info_seen = false;
    for (size_t i = 0; i + 8 <= ambiguous_destination.output_size; ++i) {
        if (ambiguous_destination.output[i+4] == 1 &&
            ambiguous_destination.output[i+5] == 0 &&
            ambiguous_destination.output[i+6] == 0x0c &&
            ambiguous_destination.output[i+7] == 0x10) {
            send_object_info_seen = true;
            break;
        }
    }
    assert(!send_object_info_seen);
    assert(mtp_wire_session_close(&session).ok());
    assert(ambiguous_destination.input_offset==ambiguous_destination.input_size);
    assert(fake.input_offset==fake.input_size);

    // Creating a remote directory must use MTP Association metadata, not a
    // zero-byte regular-file upload.
    FakeWire folder_creation{};
    response(folder_creation,0);
    data(folder_creation,0x1005,1,storage_info,sizeof(storage_info));response(folder_creation,1);
    data(folder_creation,0x1007,2,empty_handles,sizeof(empty_handles));response(folder_creation,2);
    const uint32_t created_folder_params[]={0x11223344u,kMtpWireRootParent,42u};
    response_params(folder_creation,3,created_folder_params,3);
    response(folder_creation,4);
    mtp_wire_session_init(&session,{&folder_creation,write_wire,read_wire});
    assert(mtp_wire_session_open(&session).ok());
    uint32_t folder_storage_buffer[4]{},folder_handle_buffer[32]{};
    uint8_t folder_dataset_buffer[1024]{};
    MtpWireBrowser folder_browser{};
    assert(mtp_wire_browser_init(&folder_browser,&session,folder_storage_buffer,4,
        folder_handle_buffer,32,folder_dataset_buffer,sizeof(folder_dataset_buffer)).ok());
    MtpWireFileSystemProvider folder_provider(folder_browser);
    assert(folder_provider.create_directory("287454020","NewFolder").ok());
    bool association_format_seen=false;
    for(size_t i=0;i+8<=folder_creation.output_size;++i) {
        if(folder_creation.output[i+4]==1 && folder_creation.output[i+5]==0 &&
           folder_creation.output[i+6]==0x0c && folder_creation.output[i+7]==0x10) {
            // The SendObjectInfo dataset follows its command container and
            // parameters; search the emitted bytes for the Association format.
            for(size_t j=i+12;j+44<folder_creation.output_size;++j) {
                if(folder_creation.output[j]==0x01 && folder_creation.output[j+1]==0x30 &&
                   folder_creation.output[j+38]==0x01 && folder_creation.output[j+39]==0x00) {
                    association_format_seen=true; break;
                }
            }
            break;
        }
    }
    assert(association_format_seen);
    assert(mtp_wire_session_close(&session).ok());
    assert(folder_creation.input_offset==folder_creation.input_size);

    // Existing remote folders are reused idempotently without another
    // SendObjectInfo request.
    FakeWire existing_folder{};
    response(existing_folder,0);
    data(existing_folder,0x1005,1,storage_info,sizeof(storage_info));response(existing_folder,1);
    data(existing_folder,0x1007,2,root_handles,sizeof(root_handles));response(existing_folder,2);
    data(existing_folder,0x1008,3,folder,folder_n);response(existing_folder,3);
    response(existing_folder,4);
    mtp_wire_session_init(&session,{&existing_folder,write_wire,read_wire});
    assert(mtp_wire_session_open(&session).ok());
    uint32_t existing_storage_ids[4]{},existing_handles[32]{};
    uint8_t existing_dataset[1024]{};
    MtpWireBrowser existing_browser{};
    assert(mtp_wire_browser_init(&existing_browser,&session,existing_storage_ids,4,
        existing_handles,32,existing_dataset,sizeof(existing_dataset)).ok());
    MtpWireFileSystemProvider existing_provider(existing_browser);
    assert(existing_provider.create_directory("287454020","Games").ok());
    bool duplicate_folder_create_seen=false;
    for(size_t i=0;i+8<=existing_folder.output_size;++i)
        if(existing_folder.output[i+4]==1 && existing_folder.output[i+5]==0 &&
           existing_folder.output[i+6]==0x0c && existing_folder.output[i+7]==0x10)
            duplicate_folder_create_seen=true;
    assert(!duplicate_folder_create_seen);
    assert(mtp_wire_session_close(&session).ok());

    // A regular file with the requested directory name is a hard conflict.
    FakeWire file_conflict{};
    response(file_conflict,0);
    data(file_conflict,0x1005,1,storage_info,sizeof(storage_info));response(file_conflict,1);
    data(file_conflict,0x1007,2,root_handles,sizeof(root_handles));response(file_conflict,2);
    data(file_conflict,0x1008,3,folder,folder_n);response(file_conflict,3);
    data(file_conflict,0x1008,4,file,file_n);response(file_conflict,4);
    response(file_conflict,5);
    mtp_wire_session_init(&session,{&file_conflict,write_wire,read_wire});
    assert(mtp_wire_session_open(&session).ok());
    uint32_t conflict_storage_ids[4]{},conflict_handles[32]{};
    uint8_t conflict_dataset[1024]{};
    MtpWireBrowser conflict_browser{};
    assert(mtp_wire_browser_init(&conflict_browser,&session,conflict_storage_ids,4,
        conflict_handles,32,conflict_dataset,sizeof(conflict_dataset)).ok());
    MtpWireFileSystemProvider conflict_provider(conflict_browser);
    assert(conflict_provider.create_directory("287454020","save.dat").code==ErrorCode::IoError);
    assert(mtp_wire_session_close(&session).ok());

    // A malformed folder-creation response tuple is rejected as a protocol error.
    FakeWire bad_folder_tuple{};
    response(bad_folder_tuple,0);
    data(bad_folder_tuple,0x1005,1,storage_info,sizeof(storage_info));response(bad_folder_tuple,1);
    data(bad_folder_tuple,0x1007,2,empty_handles,sizeof(empty_handles));response(bad_folder_tuple,2);
    const uint32_t bad_folder_params[]={0x11223344u,7u,43u};
    response_params(bad_folder_tuple,3,bad_folder_params,3);
    response(bad_folder_tuple,4);
    mtp_wire_session_init(&session,{&bad_folder_tuple,write_wire,read_wire});
    assert(mtp_wire_session_open(&session).ok());
    uint32_t bad_storage_ids[4]{},bad_handles[32]{};
    uint8_t bad_dataset[1024]{};
    MtpWireBrowser bad_browser{};
    assert(mtp_wire_browser_init(&bad_browser,&session,bad_storage_ids,4,
        bad_handles,32,bad_dataset,sizeof(bad_dataset)).ok());
    MtpWireFileSystemProvider bad_provider(bad_browser);
    assert(bad_provider.create_directory("287454020","BadFolder").code==ErrorCode::ProtocolError);
    assert(mtp_wire_session_close(&session).ok());

    bool payload_seen = false;
    for (size_t i = 0; i + upload_bytes.size() <= fake.output_size; ++i) {
        if (std::memcmp(fake.output + i, upload_bytes.data(), upload_bytes.size()) == 0) {
            payload_seen = true;
            break;
        }
    }
    assert(payload_seen);

    // A persisted pending record is restored by a newly created provider.
    // Recovery after restart always requires explicit review; it must not
    // issue DeleteObject merely because the connected device is available.
    char journal_directory_template[] = "/tmp/mtp-provider-journal-XXXXXX";
    char* journal_directory = ::mkdtemp(journal_directory_template);
    assert(journal_directory != nullptr);
    const int journal_directory_fd = ::open(journal_directory, O_RDONLY | O_DIRECTORY);
    assert(journal_directory_fd >= 0);
    {
        PendingUploadJournal journal(journal_directory_fd);
        assert(journal.available());
        assert(journal.store_pending(0x11223344u, 77u, "SERIAL-A").ok());

        FakeWire restored_fake{};
        response(restored_fake, 0); // OpenSession
        data(restored_fake, 0x1004, 1, storage_ids, sizeof(storage_ids));
        response(restored_fake, 1); // GetStorageIDs
        data(restored_fake, 0x1005, 2, storage_info, sizeof(storage_info));
        response(restored_fake, 2); // GetStorageInfo
        response(restored_fake, 3); // CloseSession

        MtpWireSession restored_session{};
        mtp_wire_session_init(&restored_session, {&restored_fake, write_wire, read_wire});
        assert(mtp_wire_session_open(&restored_session).ok());
        uint32_t restored_storage_ids[4]{}, restored_handles[32]{};
        uint8_t restored_dataset[1024]{};
        MtpWireBrowser restored_browser{};
        assert(mtp_wire_browser_init(&restored_browser, &restored_session,
            restored_storage_ids, 4, restored_handles, 32,
            restored_dataset, sizeof(restored_dataset)).ok());

        MtpWireFileSystemProvider restored_provider(restored_browser, &journal, true);
        std::vector<StorageRoot> restored_roots;
        assert(restored_provider.enumerate_roots(restored_roots).ok());
        assert(restored_roots.size() == 1);
        assert(restored_provider.has_pending_upload_cleanup());
        assert(restored_provider.pending_cleanup_confirmation_required());
        assert(restored_provider.pending_upload_device_serial() == "SERIAL-A");
        restored_provider.reset_device_identity_cache();
        assert(restored_provider.pending_cleanup_confirmation_required());

        std::unique_ptr<AtomicFileWriter> blocked_writer;
        assert(restored_provider.create_atomic_writer("287454020", blocked_writer).code ==
               ErrorCode::PermissionDenied);
        assert(blocked_writer == nullptr);

        bool delete_object_seen = false;
        for (size_t i = 0; i + 8 <= restored_fake.output_size; ++i) {
            if (restored_fake.output[i + 4] == 1 &&
                restored_fake.output[i + 5] == 0 &&
                restored_fake.output[i + 6] == 0x1b &&
                restored_fake.output[i + 7] == 0x10) {
                delete_object_seen = true;
                break;
            }
        }
        assert(!delete_object_seen);
        assert(mtp_wire_session_close(&restored_session).ok());
    }
    // A recovered pre-creation intent has no safe object handle. It must
    // remain visible, block further writes, and never trigger DeleteObject.
    {
        PendingUploadJournal journal(journal_directory_fd);
        assert(journal.store_intent(0x11223344u, kMtpWireRootParent, 4,
                                   "orphaned.bin", "SERIAL-A").ok());
        FakeWire intent_fake{};
        response(intent_fake, 0); // OpenSession
        data(intent_fake, 0x1004, 1, storage_ids, sizeof(storage_ids));
        response(intent_fake, 1); // GetStorageIDs
        data(intent_fake, 0x1005, 2, storage_info, sizeof(storage_info));
        response(intent_fake, 2); // GetStorageInfo
        response(intent_fake, 3); // CloseSession
        MtpWireSession intent_session{};
        mtp_wire_session_init(&intent_session, {&intent_fake, write_wire, read_wire});
        assert(mtp_wire_session_open(&intent_session).ok());
        uint32_t intent_storage_ids[4]{}, intent_handles[32]{};
        uint8_t intent_dataset[1024]{};
        MtpWireBrowser intent_browser{};
        assert(mtp_wire_browser_init(&intent_browser, &intent_session,
            intent_storage_ids, 4, intent_handles, 32,
            intent_dataset, sizeof(intent_dataset)).ok());
        MtpWireFileSystemProvider intent_provider(intent_browser, &journal, true);
        std::vector<StorageRoot> intent_roots;
        assert(intent_provider.enumerate_roots(intent_roots).ok());
        assert(intent_provider.has_pending_upload_cleanup());
        assert(intent_provider.pending_upload_intent_unresolved());
        assert(intent_provider.pending_cleanup_confirmation_required());
        assert(intent_provider.retry_pending_upload_cleanup().ok());
        std::unique_ptr<AtomicFileWriter> blocked_intent_writer;
        assert(intent_provider.create_atomic_writer(
            "287454020", blocked_intent_writer).code == ErrorCode::PermissionDenied);
        assert(blocked_intent_writer == nullptr);
        bool delete_for_intent_seen = false;
        for (size_t i = 0; i + 8 <= intent_fake.output_size; ++i) {
            if (intent_fake.output[i + 4] == 1 && intent_fake.output[i + 5] == 0 &&
                intent_fake.output[i + 6] == 0x1b && intent_fake.output[i + 7] == 0x10)
                delete_for_intent_seen = true;
        }
        assert(!delete_for_intent_seen);
        // Explicit review acknowledgement clears only the journal metadata;
        // it does not issue DeleteObject for an unknown remote handle.
        assert(intent_provider.acknowledge_pending_upload_intent_reviewed().ok());
        assert(!intent_provider.has_pending_upload_cleanup());
        PendingUploadJournalEntry acknowledged_entry{};
        bool acknowledged_found = false;
        assert(journal.load(acknowledged_entry, acknowledged_found).ok());
        assert(acknowledged_found);
        assert(acknowledged_entry.state == PendingUploadJournalState::Cleared);
        assert(mtp_wire_session_close(&intent_session).ok());
    }
    (void)::unlink((std::string(active_journal_directory) + "/.ps5-mtp-upload-journal").c_str());
    (void)::close(active_journal_directory_fd);
    (void)::rmdir(active_journal_directory);
    (void)::unlink((std::string(journal_directory) + "/.ps5-mtp-upload-journal").c_str());
    (void)::close(journal_directory_fd);
    (void)::rmdir(journal_directory);
    return 0;
}
