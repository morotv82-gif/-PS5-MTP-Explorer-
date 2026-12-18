#include "mtp_explorer/mtp_wire_browser.hpp"
#include <cassert>
#include <cstdint>
#include <cstring>

using namespace mtp_explorer;

struct FakeWire {
    uint8_t input[4096]{};
    size_t input_size{0};
    size_t input_offset{0};
    size_t max_chunk{9};
};
static void append_bytes(FakeWire& f,const uint8_t* p,size_t n) {
    assert(f.input_size+n<=sizeof(f.input));
    for(size_t i=0;i<n;++i)f.input[f.input_size++]=p[i];
}
static void append_container(FakeWire& f,uint32_t length,MtpContainerType type,
                             uint16_t code,uint32_t tx) {
    uint8_t h[kMtpContainerHeaderSize]{};
    assert(encode_mtp_container_header({length,type,code,tx},h,sizeof(h),UINT32_MAX));
    append_bytes(f,h,sizeof(h));
}
static void append_response_code(FakeWire& f,uint32_t tx,uint16_t code) {
    append_container(f,12,MtpContainerType::Response,code,tx);
}
static void append_response(FakeWire& f,uint32_t tx) {
    append_response_code(f,tx,0x2001);
}
static void append_data(FakeWire& f,uint16_t op,uint32_t tx,const uint8_t* data,size_t size) {
    append_container(f,static_cast<uint32_t>(12+size),MtpContainerType::Data,op,tx);
    append_bytes(f,data,size);
}
static int fake_read(void* context,uint8_t* out,uint32_t capacity,uint32_t* actual) {
    auto& f=*static_cast<FakeWire*>(context);
    size_t n=f.input_size-f.input_offset;
    if(n>capacity)n=capacity;
    if(n>f.max_chunk)n=f.max_chunk;
    for(size_t i=0;i<n;++i)out[i]=f.input[f.input_offset+i];
    f.input_offset+=n;*actual=static_cast<uint32_t>(n);return 0;
}
static int fake_write(void*,const uint8_t*,uint32_t size,uint32_t* actual) {
    *actual=size;return 0;
}
static void put16(uint8_t* p,uint16_t v){p[0]=static_cast<uint8_t>(v);p[1]=static_cast<uint8_t>(v>>8);}
static void put32(uint8_t* p,uint32_t v){put16(p,static_cast<uint16_t>(v));put16(p+2,static_cast<uint16_t>(v>>16));}
static size_t put_string(uint8_t* out,const char* value) {
    const size_t n=std::strlen(value);
    out[0]=static_cast<uint8_t>(n+1);
    for(size_t i=0;i<n;++i){out[1+i*2]=static_cast<uint8_t>(value[i]);out[2+i*2]=0;}
    out[1+n*2]=0;out[2+n*2]=0;
    return 3+n*2;
}
static size_t make_object(uint8_t* out,uint32_t handle,bool folder,const char* name) {
    for(size_t i=0;i<52;++i)out[i]=0;
    put32(out,0x11223344u);
    put16(out+4,folder?0x3001:0x3000);
    put32(out+8,folder?0:123);
    put32(out+38,kMtpWireRootParent);
    put16(out+42,folder?1:0);
    size_t n=52;
    n+=put_string(out+n,name);
    n+=put_string(out+n,"");
    n+=put_string(out+n,"");
    n+=put_string(out+n,"");
    (void)handle;
    return n;
}
int main() {
    FakeWire fake{};
    const uint8_t storage_ids[]={1,0,0,0,0x44,0x33,0x22,0x11};
    const uint8_t storage_info[]={
        3,0,2,0,1,0, 0x00,0x10,0,0,0,0,0,0,
        0x00,0x08,0,0,0,0,0,0, 0x34,0x12,0,0, 0,0
    };
    const uint8_t root_handles[]={3,0,0,0,7,0,0,0,8,0,0,0,9,0,0,0};
    const uint8_t empty_handles[]={0,0,0,0};
    uint8_t folder_info[128]{},file_info[128]{},unknown_size_info[128]{};
    const size_t folder_size=make_object(folder_info,7,true,"Games");
    const size_t file_size=make_object(file_info,8,false,"save.dat");
    std::memcpy(unknown_size_info,file_info,file_size);
    put32(unknown_size_info+8,0xffffffffu);

    append_response(fake,0); // OpenSession
    append_data(fake,0x1004,1,storage_ids,sizeof(storage_ids));append_response(fake,1);
    append_data(fake,0x1005,2,storage_info,sizeof(storage_info));append_response(fake,2);
    append_data(fake,0x1007,3,root_handles,sizeof(root_handles));append_response(fake,3);
    append_data(fake,0x1008,4,folder_info,folder_size);append_response(fake,4);
    append_data(fake,0x1008,5,file_info,file_size);append_response(fake,5);
    const uint8_t malformed_info[]={0,0,0,0};
    append_data(fake,0x1008,6,malformed_info,sizeof(malformed_info));
    append_response(fake,6); // Malformed metadata for one object must not hide its siblings.
    append_data(fake,0x1008,7,unknown_size_info,file_size);append_response(fake,7);
    append_response_code(fake,8,0x2009); // The device rejects a second metadata lookup.
    append_data(fake,0x1008,9,folder_info,folder_size);append_response(fake,9);
    append_data(fake,0x1007,10,empty_handles,sizeof(empty_handles));append_response(fake,10);
    append_data(fake,0x1007,11,root_handles,sizeof(root_handles));append_response(fake,11);
    append_response(fake,12); // CloseSession

    MtpWireSession session{};
    mtp_wire_session_init(&session,{&fake,fake_write,fake_read});
    assert(mtp_wire_session_open(&session).ok());

    uint32_t storages[2]{},handles[16]{};
    uint8_t dataset[1024]{};
    MtpWireBrowser browser{};
    assert(mtp_wire_browser_init(&browser,&session,storages,2,handles,16,
                                 dataset,sizeof(dataset)).ok());
    assert(mtp_wire_browser_refresh_storages(&browser).ok());
    assert(browser.storage_count==1 && storages[0]==0x11223344u);
    assert(mtp_wire_browser_open_storage(&browser,storages[0]).ok());
    assert(browser.object_count==3);

    MtpWireBrowserEntry page[3]{};
    size_t written=0;
    assert(mtp_wire_browser_get_page(&browser,0,page,3,&written).ok());
    assert(written==3);
    assert(page[0].handle==7 && page[0].is_directory==1);
    assert(std::strcmp(page[0].filename,"Games")==0);
    assert(page[1].handle==8 && page[1].is_directory==0);
    assert(page[1].size_bytes==123 && page[1].size_known);
    assert(std::strcmp(page[1].filename,"save.dat")==0);
    assert(page[2].handle==9 && page[2].metadata_valid==0);
    assert(std::strncmp(page[2].filename,"Unavailable object #9",21)==0);
    size_t unknown_written=0;
    assert(mtp_wire_browser_get_page(&browser,1,page+1,1,&unknown_written).ok());
    assert(unknown_written==1 && page[1].handle==8 && page[1].size_known==0);
    size_t rejected_written=0;
    assert(mtp_wire_browser_get_page(&browser,1,page+1,1,&rejected_written).ok());
    assert(rejected_written==1 && page[1].handle==8 && page[1].metadata_valid==0);

    assert(mtp_wire_browser_enter_directory(&browser,7).ok());
    assert(browser.depth==1 && browser.object_count==0);
    assert(mtp_wire_browser_go_parent(&browser).ok());
    assert(browser.depth==0 && browser.object_count==3);
    assert(mtp_wire_session_close(&session).ok());
    assert(fake.input_offset==fake.input_size);
    return 0;
}
