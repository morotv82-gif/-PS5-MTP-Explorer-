#include "mtp_explorer/mtp_storage_info.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace mtp_explorer;

int main() {
    const std::uint8_t valid[] = {
        2, 0, 0, 0,
        1, 0, 0, 0,
        0x00, 0x10, 0x00, 0x00
    };
    std::vector<std::uint32_t> ids;
    assert(parse_mtp_storage_ids(valid, sizeof(valid), ids).ok());
    assert(ids.size() == 2);
    assert(ids[0] == 1);
    assert(ids[1] == 0x1000);

    const std::uint8_t empty[] = {0, 0, 0, 0};
    assert(parse_mtp_storage_ids(empty, sizeof(empty), ids).ok());
    assert(ids.empty());

    const std::uint8_t truncated[] = {1, 0, 0, 0, 7, 0};
    assert(!parse_mtp_storage_ids(truncated, sizeof(truncated), ids).ok());

    const std::uint8_t trailing[] = {0, 0, 0, 0, 0};
    assert(!parse_mtp_storage_ids(trailing, sizeof(trailing), ids).ok());

    const std::uint8_t excessive[] = {1, 4, 0, 0};
    assert(!parse_mtp_storage_ids(excessive, sizeof(excessive), ids).ok());
    return 0;
}
