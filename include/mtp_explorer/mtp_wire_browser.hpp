#pragma once

#include "mtp_explorer/mtp_wire_browse.hpp"

#include <stddef.h>
#include <stdint.h>

namespace mtp_explorer {

constexpr size_t kMtpWireBrowserMaxDepth = 32;
constexpr uint32_t kMtpWireRootParent = 0xffffffffu;
constexpr uint16_t kMtpWireAssociationFormat = 0x3001;
constexpr uint16_t kMtpWireGenericFolder = 0x0001;

struct MtpWireBrowserEntry {
    uint32_t handle{0};
    uint32_t size_bytes{0};
    uint32_t parent_handle{0};
    uint16_t object_format{0};
    uint16_t association_type{0};
    uint8_t is_directory{0};
    uint8_t size_known{0};
    uint8_t metadata_valid{1};
    char filename[kMtpBrowseStringCapacity]{};
};

struct MtpWireBrowser {
    MtpWireSession* session{nullptr};
    uint32_t* storage_ids{nullptr};
    size_t storage_capacity{0};
    size_t storage_count{0};
    uint32_t* object_handles{nullptr};
    size_t object_capacity{0};
    size_t object_count{0};
    MtpWireDatasetBuffer dataset{};
    MtpWireStorageInfo storage_info{};
    uint32_t current_storage_id{0};
    uint32_t directory_stack[kMtpWireBrowserMaxDepth]{};
    size_t depth{0};
    uint8_t storage_open{0};
};

// All arrays and the dataset scratch buffer are owned by the caller and must
// remain alive for the browser lifetime. Root's parent handle is 0xffffffff.
MtpWireStatus mtp_wire_browser_init(MtpWireBrowser* browser, MtpWireSession* session,
                                    uint32_t* storage_ids, size_t storage_capacity,
                                    uint32_t* object_handles, size_t object_capacity,
                                    uint8_t* dataset_memory, size_t dataset_capacity) noexcept;
MtpWireStatus mtp_wire_browser_refresh_storages(MtpWireBrowser* browser) noexcept;
MtpWireStatus mtp_wire_browser_open_storage(MtpWireBrowser* browser,
                                            uint32_t storage_id) noexcept;
MtpWireStatus mtp_wire_browser_refresh_directory(MtpWireBrowser* browser) noexcept;
MtpWireStatus mtp_wire_browser_enter_directory(MtpWireBrowser* browser,
                                                uint32_t object_handle) noexcept;
MtpWireStatus mtp_wire_browser_go_parent(MtpWireBrowser* browser) noexcept;
MtpWireStatus mtp_wire_browser_get_page(MtpWireBrowser* browser, size_t page_offset,
                                         MtpWireBrowserEntry* entries,
                                         size_t page_capacity,
                                         size_t* entries_written) noexcept;

} // namespace mtp_explorer
