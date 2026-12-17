#include "mtp_explorer/mtp_object_info.hpp"
#include <cassert>
#include <cstdint>
#include <vector>
using namespace mtp_explorer;
int main() {
    const std::uint8_t valid[] = {3,0,0,0, 1,0,0,0, 0x34,0x12,0,0, 0xff,0xff,0xff,0xff};
    std::vector<std::uint32_t> handles;
    assert(parse_mtp_object_handles(valid,sizeof(valid),handles).ok());
    assert(handles.size()==3 && handles[0]==1 && handles[1]==0x1234 && handles[2]==0xffffffffu);
    const std::uint8_t empty[]={0,0,0,0};
    assert(parse_mtp_object_handles(empty,sizeof(empty),handles).ok() && handles.empty());
    const std::uint8_t truncated[]={1,0,0,0,1,0};
    assert(!parse_mtp_object_handles(truncated,sizeof(truncated),handles).ok());
    const std::uint8_t trailing[]={0,0,0,0,0};
    assert(!parse_mtp_object_handles(trailing,sizeof(trailing),handles).ok());
    const std::uint8_t excessive[]={1,0,1,0};
    assert(!parse_mtp_object_handles(excessive,sizeof(excessive),handles).ok());
    return 0;
}
