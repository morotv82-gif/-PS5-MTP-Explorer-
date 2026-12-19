#include "mtp_explorer/mtp_wire_browser.hpp"


namespace mtp_explorer {
namespace {
MtpWireStatus invalid() noexcept { return {MtpWireError::InvalidArgument, 0}; }
bool is_directory(const MtpWireObjectInfo& info) noexcept {
    return info.object_format == kMtpWireAssociationFormat &&
           info.association_type == kMtpWireGenericFolder;
}
void copy_name(char* destination, const char* source) noexcept {
    size_t i = 0;
    while (i + 1 < kMtpBrowseStringCapacity && source[i] != 0) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = 0;
}
void make_unavailable_entry(MtpWireBrowserEntry& entry,
                            uint32_t handle) noexcept {
    entry.handle = handle;
    entry.metadata_valid = 0;
    const char prefix[] = "Unavailable object #";
    size_t name_offset = 0;
    while (name_offset + 1 < sizeof(entry.filename) &&
           name_offset < sizeof(prefix) - 1) {
        entry.filename[name_offset] = prefix[name_offset];
        ++name_offset;
    }
    char digits[10]{};
    size_t digit_count = 0;
    uint32_t value = handle;
    do {
        digits[digit_count++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value && digit_count < sizeof(digits));
    while (digit_count && name_offset + 1 < sizeof(entry.filename))
        entry.filename[name_offset++] = digits[--digit_count];
    entry.filename[name_offset] = 0;
}
}

MtpWireStatus mtp_wire_browser_init(MtpWireBrowser* browser, MtpWireSession* session,
                                    uint32_t* storage_ids, size_t storage_capacity,
                                    uint32_t* object_handles, size_t object_capacity,
                                    uint8_t* dataset_memory, size_t dataset_capacity) noexcept {
    if (!browser || !session || !storage_ids || storage_capacity == 0 ||
        !object_handles || object_capacity == 0 || !dataset_memory || dataset_capacity < 4)
        return invalid();
    *browser = {};
    browser->session = session;
    browser->storage_ids = storage_ids;
    browser->storage_capacity = storage_capacity;
    browser->object_handles = object_handles;
    browser->object_capacity = object_capacity;
    browser->dataset = {dataset_memory, dataset_capacity, 0};
    return {};
}

MtpWireStatus mtp_wire_browser_refresh_storages(MtpWireBrowser* browser) noexcept {
    if (!browser || !browser->session || !browser->storage_ids) return invalid();
    browser->storage_count = 0;
    return mtp_wire_get_storage_ids(browser->session, browser->storage_ids,
                                    browser->storage_capacity, &browser->storage_count);
}

MtpWireStatus mtp_wire_browser_refresh_directory(MtpWireBrowser* browser) noexcept {
    if (!browser || !browser->session || !browser->storage_open ||
        !browser->object_handles || !browser->dataset.data) return invalid();
    const uint32_t parent = browser->depth
        ? browser->directory_stack[browser->depth - 1] : kMtpWireRootParent;
    browser->object_count = 0;
    return mtp_wire_get_object_handles_into(browser->session, browser->current_storage_id,
                                            0, parent, &browser->dataset,
                                            browser->object_handles, browser->object_capacity,
                                            &browser->object_count);
}

MtpWireStatus mtp_wire_browser_open_storage(MtpWireBrowser* browser,
                                            uint32_t storage_id) noexcept {
    if (!browser || !browser->session || !browser->dataset.data) return invalid();
    MtpWireStorageInfo info{};
    MtpWireStatus status = mtp_wire_get_storage_info(browser->session, storage_id,
                                                      &browser->dataset, &info);
    if (!status.ok()) return status;
    browser->storage_info = info;
    browser->current_storage_id = storage_id;
    browser->depth = 0;
    browser->storage_open = 1;
    status = mtp_wire_browser_refresh_directory(browser);
    if (!status.ok()) {
        browser->storage_open = 0;
        browser->object_count = 0;
    }
    return status;
}

MtpWireStatus mtp_wire_browser_enter_directory(MtpWireBrowser* browser,
                                                uint32_t object_handle) noexcept {
    if (!browser || !browser->storage_open || !browser->session ||
        browser->depth >= kMtpWireBrowserMaxDepth) return invalid();
    MtpWireObjectInfo info{};
    MtpWireStatus status = mtp_wire_get_object_info(browser->session, object_handle,
                                                     &browser->dataset, &info);
    if (!status.ok()) return status;
    if (!is_directory(info)) return invalid();
    if (info.storage_id != browser->current_storage_id) return invalid();
    const uint32_t current_parent = browser->depth
        ? browser->directory_stack[browser->depth - 1] : kMtpWireRootParent;
    if (info.parent_object != current_parent) return invalid();
    const size_t previous_count = browser->object_count;
    browser->directory_stack[browser->depth++] = object_handle;
    status = mtp_wire_browser_refresh_directory(browser);
    if (!status.ok()) {
        --browser->depth;
        browser->object_count = previous_count;
    }
    return status;
}

MtpWireStatus mtp_wire_browser_go_parent(MtpWireBrowser* browser) noexcept {
    if (!browser || !browser->storage_open || browser->depth == 0) return invalid();
    const size_t previous_count = browser->object_count;
    --browser->depth;
    MtpWireStatus status = mtp_wire_browser_refresh_directory(browser);
    if (!status.ok()) {
        ++browser->depth;
        browser->object_count = previous_count;
    }
    return status;
}

MtpWireStatus mtp_wire_browser_get_page(MtpWireBrowser* browser, size_t page_offset,
                                         MtpWireBrowserEntry* entries,
                                         size_t page_capacity,
                                         size_t* entries_written) noexcept {
    if (!browser || !browser->storage_open || !entries || !entries_written ||
        page_offset > browser->object_count) return invalid();
    *entries_written = 0;
    size_t remaining = browser->object_count - page_offset;
    const size_t count = remaining < page_capacity ? remaining : page_capacity;
    for (size_t i = 0; i < count; ++i) {
        MtpWireObjectInfo info{};
        const uint32_t handle = browser->object_handles[page_offset + i];
        MtpWireStatus status = mtp_wire_get_object_info(browser->session, handle,
                                                         &browser->dataset, &info);
        MtpWireBrowserEntry entry{};
        entry.handle = handle;
        if (!status.ok()) {
            // A device-side rejection or malformed per-object metadata does
            // not invalidate the already-read handle list. Keep the entry
            // visible but non-actionable; transport/session failures remain fatal.
            if (!browser->session || browser->session->poisoned ||
                (status.error != MtpWireError::ProtocolError &&
                 status.error != MtpWireError::MalformedDataset &&
                 status.error != MtpWireError::OutputTooSmall))
                return status;
            make_unavailable_entry(entry, handle);
            entries[i] = entry;
            ++*entries_written;
            continue;
        }
        const uint32_t expected_parent = browser->depth
            ? browser->directory_stack[browser->depth - 1] : kMtpWireRootParent;
        if (info.storage_id != browser->current_storage_id ||
            info.parent_object != expected_parent) {
            make_unavailable_entry(entry, handle);
            entries[i] = entry;
            ++*entries_written;
            continue;
        }
        entry.size_bytes = info.compressed_size;
        entry.parent_handle = info.parent_object;
        entry.object_format = info.object_format;
        entry.association_type = info.association_type;
        entry.is_directory = is_directory(info) ? 1 : 0;
        entry.size_known = !entry.is_directory && info.compressed_size != 0xffffffffu;
        copy_name(entry.filename, info.filename);
        entries[i] = entry;
        ++*entries_written;
    }
    return {};
}

} // namespace mtp_explorer
