#include "mtp_explorer/mtp_object_info_upload.hpp"

#include <limits>

namespace mtp_explorer {
namespace {

void put_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
}
void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        out.push_back(static_cast<std::uint8_t>(value >> (i * 8)));
}

bool append_mtp_string(const std::string& input, std::vector<std::uint8_t>& out) {
    std::vector<std::uint16_t> units;
    for (std::size_t i = 0; i < input.size();) {
        const auto lead = static_cast<unsigned char>(input[i]);
        std::uint32_t cp = 0;
        std::size_t count = 0;
        if (lead <= 0x7f) { cp = lead; count = 1; }
        else if (lead >= 0xc2 && lead <= 0xdf) { cp = lead & 0x1f; count = 2; }
        else if (lead >= 0xe0 && lead <= 0xef) { cp = lead & 0x0f; count = 3; }
        else if (lead >= 0xf0 && lead <= 0xf4) { cp = lead & 0x07; count = 4; }
        else return false;
        if (i + count > input.size()) return false;
        for (std::size_t j = 1; j < count; ++j) {
            const auto c = static_cast<unsigned char>(input[i + j]);
            if ((c & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (c & 0x3f);
        }
        if ((count == 2 && cp < 0x80) || (count == 3 && cp < 0x800) ||
            (count == 4 && cp < 0x10000) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff) || cp == 0)
            return false;
        if (cp < 0x20 || (cp >= 0x7f && cp <= 0x9f)) return false;
        if (cp == '/' || cp == '\\') return false;
        if (cp <= 0xffff) units.push_back(static_cast<std::uint16_t>(cp));
        else {
            cp -= 0x10000;
            units.push_back(static_cast<std::uint16_t>(0xd800 + (cp >> 10)));
            units.push_back(static_cast<std::uint16_t>(0xdc00 + (cp & 0x3ff)));
        }
        if (units.size() > 254) return false;
        i += count;
    }
    if (units.empty()) {
        out.push_back(0);
        return true;
    }
    out.push_back(static_cast<std::uint8_t>(units.size() + 1));
    for (std::uint16_t unit : units) put_u16(out, unit);
    put_u16(out, 0);
    return true;
}

} // namespace

Status build_mtp_object_info_dataset(const MtpObjectInfoUpload& upload,
                                     std::vector<std::uint8_t>& dataset) {
    if (upload.filename.empty())
        return Status::failure(ErrorCode::InvalidArgument, "Upload filename is empty");
    if (upload.size_bytes > std::numeric_limits<std::uint32_t>::max())
        return Status::failure(ErrorCode::InvalidArgument, "Object size exceeds standard MTP ObjectInfo limit");
    const bool directory = upload.object_format == kMtpFormatAssociation;
    if (directory && (upload.size_bytes != 0 ||
                      upload.association_type != kMtpAssociationGenericFolder))
        return Status::failure(ErrorCode::InvalidArgument,
                               "MTP directory metadata requires zero size and generic-folder association");
    if (!directory && upload.association_type != 0)
        return Status::failure(ErrorCode::InvalidArgument,
                               "File metadata cannot declare a folder association");

    std::vector<std::uint8_t> out;
    out.reserve(80 + upload.filename.size() * 2);
    put_u32(out, upload.storage_id);
    put_u16(out, upload.object_format);
    put_u16(out, 0);
    put_u32(out, static_cast<std::uint32_t>(upload.size_bytes));
    put_u16(out, 0);
    put_u32(out, 0);
    put_u32(out, 0);
    put_u32(out, 0);
    put_u32(out, 0);
    put_u32(out, 0);
    put_u32(out, 0);
    put_u32(out, upload.parent_object);
    put_u16(out, upload.association_type);
    put_u32(out, 0);
    put_u32(out, 0);
    if (!append_mtp_string(upload.filename, out) ||
        !append_mtp_string("", out) || !append_mtp_string("", out) ||
        !append_mtp_string("", out))
        return Status::failure(ErrorCode::InvalidArgument, "Filename is not a valid safe UTF-8 MTP filename");
    dataset = std::move(out);
    return Status::success();
}

} // namespace mtp_explorer
