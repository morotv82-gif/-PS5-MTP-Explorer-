#pragma once

#include "mtp_explorer/result.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mtp_explorer {

constexpr std::uint16_t kMtpFormatUndefined = 0x3000;
constexpr std::uint16_t kMtpFormatAssociation = 0x3001;
constexpr std::uint16_t kMtpAssociationGenericFolder = 0x0001;

struct MtpObjectInfoUpload {
    std::string filename;
    std::uint64_t size_bytes{0};
    std::uint32_t storage_id{0};
    std::uint32_t parent_object{0};
    std::uint16_t object_format{kMtpFormatUndefined};
    std::uint16_t association_type{0};
};

// Builds the ObjectInfo dataset payload (without the 12-byte MTP container header).
Status build_mtp_object_info_dataset(const MtpObjectInfoUpload& upload,
                                     std::vector<std::uint8_t>& dataset);

} // namespace mtp_explorer
