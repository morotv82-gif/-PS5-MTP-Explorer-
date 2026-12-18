#include "ps5_usb_mtp_connection.hpp"
#include "ps5_storage_root_registry.hpp"

#include "mtp_explorer/controller_browser.hpp"
#include "mtp_explorer/composite_filesystem_provider.hpp"
#include "mtp_explorer/file_browser_model.hpp"
#include "mtp_explorer/file_copy_service.hpp"
#include "mtp_explorer/directory_copy_planner.hpp"
#include "mtp_explorer/mtp_wire_browser.hpp"
#include "mtp_explorer/mtp_wire_file_system_provider.hpp"
#include "mtp_explorer/pending_upload_journal.hpp"
#include "mtp_explorer/posix_filesystem_provider.hpp"
#include "mtp_explorer/runtime_compatibility.hpp"
#include "mtp_explorer/transfer_manager.hpp"

#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <memory>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr int kScreenWidth = 1920;
constexpr int kScreenHeight = 1080;
constexpr int kRowHeight = 48;
constexpr int kTextScale = 2;
constexpr std::size_t kStorageCapacity = 1024;
constexpr std::size_t kObjectCapacity = 65536;
constexpr std::size_t kDatasetCapacity = 16 * 1024;

std::uint32_t storage_ids[kStorageCapacity]{};
std::uint32_t object_handles[kObjectCapacity]{};
std::uint8_t dataset_memory[kDatasetCapacity]{};
mtp_explorer::MtpWireBrowser browser{};
mtp_explorer::PendingUploadJournal* upload_journal = nullptr;

struct Glyph {
    char character;
    std::uint8_t rows[7];
};

const Glyph kFont[] = {
    {' ',{0,0,0,0,0,0,0}},
    {'A',{14,17,17,31,17,17,17}}, {'B',{30,17,17,30,17,17,30}},
    {'C',{14,17,16,16,16,17,14}}, {'D',{30,17,17,17,17,17,30}},
    {'E',{31,16,16,30,16,16,31}}, {'F',{31,16,16,30,16,16,16}},
    {'G',{14,17,16,23,17,17,15}}, {'H',{17,17,17,31,17,17,17}},
    {'I',{14,4,4,4,4,4,14}}, {'J',{7,2,2,2,18,18,12}},
    {'K',{17,18,20,24,20,18,17}}, {'L',{16,16,16,16,16,16,31}},
    {'M',{17,27,21,21,17,17,17}}, {'N',{17,25,21,19,17,17,17}},
    {'O',{14,17,17,17,17,17,14}}, {'P',{30,17,17,30,16,16,16}},
    {'Q',{14,17,17,17,21,18,13}}, {'R',{30,17,17,30,20,18,17}},
    {'S',{15,16,16,14,1,1,30}}, {'T',{31,4,4,4,4,4,4}},
    {'U',{17,17,17,17,17,17,14}}, {'V',{17,17,17,17,17,10,4}},
    {'W',{17,17,17,21,21,21,10}}, {'X',{17,17,10,4,10,17,17}},
    {'Y',{17,17,10,4,4,4,4}}, {'Z',{31,1,2,4,8,16,31}},
    {'0',{14,17,19,21,25,17,14}}, {'1',{4,12,4,4,4,4,14}},
    {'2',{14,17,1,2,4,8,31}}, {'3',{30,1,1,14,1,1,30}},
    {'4',{2,6,10,18,31,2,2}}, {'5',{31,16,16,30,1,1,30}},
    {'6',{14,16,16,30,17,17,14}}, {'7',{31,1,2,4,8,8,8}},
    {'8',{14,17,17,14,17,17,14}}, {'9',{14,17,17,15,1,1,14}},
    {'-',{0,0,0,31,0,0,0}}, {'_',{0,0,0,0,0,0,31}},
    {'.',{0,0,0,0,0,12,12}}, {'/',{1,2,2,4,8,8,16}},
    {':',{0,12,12,0,12,12,0}}, {'[',{14,8,8,8,8,8,14}},
    {']',{14,2,2,2,2,2,14}}, {'?',{14,17,1,2,4,0,4}},
    {'!',{4,4,4,4,4,0,4}}, {'(',{2,4,8,8,8,4,2}},
    {')',{8,4,2,2,2,4,8}}, {'+',{0,4,4,31,4,4,0}},
    {'#',{10,31,10,10,31,10,0}}, {'=',{0,31,0,31,0,0,0}},
    {'>',{16,8,4,2,4,8,16}}, {'<',{1,2,4,8,4,2,1}},
    {',',{0,0,0,0,4,4,8}}, {'\'',{4,4,8,0,0,0,0}}
};
const std::uint8_t kBlankGlyph[7]{};

const std::uint8_t* glyph_for(char character) {
    const unsigned char raw = static_cast<unsigned char>(character);
    if (raw >= 'a' && raw <= 'z')
        character = static_cast<char>(raw - 'a' + 'A');
    if (raw >= 128) character = '?';
    for (const auto& glyph : kFont) {
        if (glyph.character == character) return glyph.rows;
    }
    return kBlankGlyph;
}

void draw_text(SDL_Renderer* renderer, int x, int y, const std::string& text,
               int scale, SDL_Color color, int max_characters = 100) {
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    int cursor = x;
    int rendered = 0;
    for (char character : text) {
        if (rendered++ >= max_characters) break;
        const std::uint8_t* rows = glyph_for(character);
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; column < 5; ++column) {
                if ((rows[row] & (1u << (4 - column))) == 0) continue;
                SDL_Rect pixel{cursor + column * scale, y + row * scale,
                               scale, scale};
                SDL_RenderFillRect(renderer, &pixel);
            }
        }
        cursor += 6 * scale;
    }
}

void fill_rect(SDL_Renderer* renderer, int x, int y, int width, int height,
               SDL_Color color) {
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_Rect rect{x, y, width, height};
    SDL_RenderFillRect(renderer, &rect);
}

std::string clipped(const std::string& value, std::size_t limit) {
    if (value.size() <= limit) return value;
    return value.substr(0, limit > 3 ? limit - 3 : limit) + "...";
}

void rebuild_composite_provider(
    mtp_explorer::MtpWireFileSystemProvider* phone_provider,
    mtp_explorer::PosixFileSystemProvider* ps5_provider,
    std::unique_ptr<mtp_explorer::CompositeFileSystemProvider>& composite) {
    std::unique_ptr<mtp_explorer::CompositeFileSystemProvider> next(
        new mtp_explorer::CompositeFileSystemProvider());
    if (phone_provider)
        (void)next->add_provider("phone", "ANDROID", *phone_provider);
    if (ps5_provider)
        (void)next->add_provider("ps5", "PS5", *ps5_provider);
    composite = std::move(next);
}

bool connect_mtp(
    Ps5UsbMtpConnection& connection,
    std::unique_ptr<mtp_explorer::MtpWireFileSystemProvider>& phone_provider,
    mtp_explorer::PosixFileSystemProvider* ps5_provider,
    std::unique_ptr<mtp_explorer::CompositeFileSystemProvider>& composite,
    mtp_explorer::FileBrowserModel& model,
    bool& pending_cleanup_confirmation,
    std::string& status_message) {
    composite.reset();
    if (connection.connected)
        (void)ps5_usb_mtp_connection_close(&connection);

    const auto load_local_roots = [&]() {
        rebuild_composite_provider(nullptr, ps5_provider, composite);
        model = mtp_explorer::FileBrowserModel{};
        if (composite) (void)model.load_roots(*composite);
    };

    const int error = ps5_usb_mtp_connection_open(
        &connection, 8, 16, 64 * 1024, 16 * 1024 * 1024);
    if (error != 0) {
        pending_cleanup_confirmation = false;
        load_local_roots();
        status_message = "ANDROID MTP NOT CONNECTED - ERRNO " +
                         std::to_string(error) + " - PS5 ROOTS REMAIN AVAILABLE";
        return false;
    }

    mtp_explorer::MtpWireStatus wire = mtp_explorer::mtp_wire_browser_init(
        &browser, &connection.session,
        storage_ids, kStorageCapacity,
        object_handles, kObjectCapacity,
        dataset_memory, kDatasetCapacity);
    if (!wire.ok()) {
        (void)ps5_usb_mtp_connection_close(&connection);
        pending_cleanup_confirmation = false;
        load_local_roots();
        status_message = "MTP BROWSER INIT FAILED - CODE " +
                         std::to_string(static_cast<unsigned>(wire.error));
        return false;
    }

    if (!phone_provider)
        phone_provider.reset(new mtp_explorer::MtpWireFileSystemProvider(
            browser, upload_journal, true));
    phone_provider->reset_device_identity_cache();
    rebuild_composite_provider(phone_provider.get(), ps5_provider, composite);
    model = mtp_explorer::FileBrowserModel{};
    const mtp_explorer::Status roots = model.load_roots(*composite);
    if (!roots.ok()) {
        status_message = "STORAGE ENUMERATION FAILED - " + roots.message;
        composite.reset();
        (void)ps5_usb_mtp_connection_close(&connection);
        pending_cleanup_confirmation = false;
        load_local_roots();
        return false;
    }
    pending_cleanup_confirmation =
        phone_provider && phone_provider->pending_cleanup_confirmation_required();
    status_message = pending_cleanup_confirmation
        ? "UPLOAD RECOVERY RECORD NEEDS REVIEW - VERIFY DEVICE; CROSS TO DELETE, CIRCLE TO SKIP"
        : (!phone_provider->upload_recovery_available()
            ? "CONNECTED - UPLOADS DISABLED: DURABLE RECOVERY STORAGE UNAVAILABLE"
            : "CONNECTED - " + std::to_string(model.roots().size()) +
              " COMBINED STORAGE ROOTS");
    return true;
}

void best_effort_cleanup_before_exit(
    Ps5UsbMtpConnection& connection,
    mtp_explorer::MtpWireFileSystemProvider* phone_provider) {
    if (!phone_provider || !phone_provider->has_pending_upload_cleanup())
        return;

    if (connection.connected && connection.session.poisoned)
        (void)ps5_usb_mtp_connection_lost(&connection);

    if (!connection.connected) {
        const int error = ps5_usb_mtp_connection_open(
            &connection, 8, 16, 64 * 1024, 16 * 1024 * 1024);
        if (error != 0) {
            std::printf("Pending MTP cleanup deferred; reconnect errno=%d\n", error);
            return;
        }
        const mtp_explorer::MtpWireStatus wire =
            mtp_explorer::mtp_wire_browser_init(
                &browser, &connection.session,
                storage_ids, kStorageCapacity,
                object_handles, kObjectCapacity,
                dataset_memory, kDatasetCapacity);
        if (!wire.ok()) {
            std::printf("Pending MTP cleanup deferred; browser init failed=%u\n",
                        static_cast<unsigned>(wire.error));
            (void)ps5_usb_mtp_connection_close(&connection);
            return;
        }
        phone_provider->reset_device_identity_cache();
    }

    const mtp_explorer::Status cleanup =
        phone_provider->retry_pending_upload_cleanup();
    if (!cleanup.ok()) {
        std::printf("Pending MTP cleanup remains: %s\n", cleanup.message.c_str());
    } else if (phone_provider->has_pending_upload_cleanup()) {
        std::printf("Pending MTP object was not deleted because device identity needs confirmation.\n");
    } else {
        std::printf("Incomplete MTP object cleanup completed before exit.\n");
    }
}

struct CopyUiContext {
    SDL_Renderer* renderer{nullptr};
    SDL_Joystick* joystick{nullptr};
    bool cancelled{false};
    std::uint64_t transferred{0};
    std::uint64_t total{0};
};

bool copy_cancel_check(void* opaque) {
    auto* state = static_cast<CopyUiContext*>(opaque);
    if (!state) return true;
    SDL_PumpEvents();
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) state->cancelled = true;
    }
    SDL_JoystickUpdate();
    if (state->joystick && SDL_JoystickGetButton(state->joystick, 1))
        state->cancelled = true;
    const Uint8* keys = SDL_GetKeyboardState(nullptr);
    if (keys && keys[SDL_SCANCODE_ESCAPE]) state->cancelled = true;
    return state->cancelled;
}

std::uint64_t transfer_clock_ms(void*) {
    return static_cast<std::uint64_t>(SDL_GetTicks());
}

struct QueuedCopyOperationContext {
    mtp_explorer::FileCopyTaskContext* task{nullptr};
    CopyUiContext* ui{nullptr};
    mtp_explorer::TransferManager* manager{nullptr};
    std::size_t ordinal{0};
    std::size_t total_jobs{0};
    std::string display_name;
};

struct QueuedCopyProgressContext {
    mtp_explorer::TransferProgress downstream{nullptr};
    void* downstream_context{nullptr};
    QueuedCopyOperationContext* operation{nullptr};
};

void queued_copy_progress(void* opaque, std::uint64_t transferred,
                          std::uint64_t total) {
    auto* context = static_cast<QueuedCopyProgressContext*>(opaque);
    if (!context || !context->operation) return;
    if (context->downstream)
        context->downstream(context->downstream_context, transferred, total);

    auto& operation = *context->operation;
    CopyUiContext* ui = operation.ui;
    if (!ui || !ui->renderer) return;
    ui->transferred = transferred;
    ui->total = total;

    const auto rate = operation.manager->active_rate();
    const int bar_width = total
        ? static_cast<int>((static_cast<long double>(transferred) * 1200.0L) /
                           static_cast<long double>(total)) : 1200;
    const SDL_Color background{12, 18, 30, 255};
    const SDL_Color panel{23, 33, 49, 255};
    const SDL_Color accent{45, 155, 220, 255};
    const SDL_Color white{235, 242, 250, 255};
    const SDL_Color muted{145, 164, 185, 255};
    fill_rect(ui->renderer, 0, 0, kScreenWidth, kScreenHeight, background);
    fill_rect(ui->renderer, 250, 280, 1420, 650, panel);
    draw_text(ui->renderer, 330, 370, "TRANSFER QUEUE - HOLD CIRCLE TO CANCEL",
              3, white, 80);
    draw_text(ui->renderer, 330, 440,
              "JOB " + std::to_string(operation.ordinal) + " / " +
              std::to_string(operation.total_jobs), 2, muted, 50);
    draw_text(ui->renderer, 330, 490, clipped(operation.display_name, 70),
              2, white, 75);
    draw_text(ui->renderer, 330, 550,
              std::to_string(transferred) + " / " + std::to_string(total) + " BYTES",
              2, white, 80);
    fill_rect(ui->renderer, 330, 610, 1200, 24, background);
    fill_rect(ui->renderer, 330, 610,
              std::max(0, std::min(1200, bar_width)), 24, accent);
    std::uint64_t queue_remaining = 0;
    for (const auto& item : operation.manager->queue().items()) {
        if (item.job.state() != mtp_explorer::TransferState::Pending &&
            item.job.state() != mtp_explorer::TransferState::Running)
            continue;
        const std::uint64_t remaining = item.job.total_bytes() -
            item.job.transferred_bytes();
        if (remaining <= std::numeric_limits<std::uint64_t>::max() - queue_remaining)
            queue_remaining += remaining;
        else
            queue_remaining = std::numeric_limits<std::uint64_t>::max();
    }
    const std::string speed = "AVERAGE " +
        std::to_string(rate.average_bytes_per_second) + " B/S";
    const std::string eta = rate.average_bytes_per_second
        ? " QUEUE ETA " + std::to_string(
            queue_remaining / rate.average_bytes_per_second) + " S"
        : " QUEUE ETA --";
    draw_text(ui->renderer, 330, 665,
              speed + eta + " LEFT " + std::to_string(queue_remaining) + " B",
              2, muted, 105);
    draw_text(ui->renderer, 330, 715, "WAITING IN QUEUE:", 2, white, 50);
    std::size_t waiting_rows = 0;
    for (const auto& item : operation.manager->queue().items()) {
        if (item.job.state() != mtp_explorer::TransferState::Pending) continue;
        draw_text(ui->renderer, 350, 750 + static_cast<int>(waiting_rows) * 30,
                  std::to_string(waiting_rows + 1) + ". " +
                  clipped(item.job.destination(), 76),
                  1, muted, 105);
        if (++waiting_rows == 5) break;
    }
    if (waiting_rows == 0)
        draw_text(ui->renderer, 350, 750, "NO MORE PENDING JOBS", 1, muted, 55);
    SDL_RenderPresent(ui->renderer);
}

mtp_explorer::Status execute_queued_file_copy(
    void* opaque, mtp_explorer::TransferProgress progress,
    void* progress_context, mtp_explorer::CancelCheck is_cancelled,
    void* cancel_context) {
    if (!opaque)
        return mtp_explorer::Status::failure(
            mtp_explorer::ErrorCode::InvalidArgument,
            "Queued copy operation context is missing");
    auto& operation = *static_cast<QueuedCopyOperationContext*>(opaque);
    QueuedCopyProgressContext bridge{progress, progress_context, &operation};

    // Combine manager cancellation with the UI's hold-Circle cancellation.
    struct CancelBridge {
        mtp_explorer::CancelCheck manager_check;
        void* manager_context;
        CopyUiContext* ui;
    } cancel_bridge{is_cancelled, cancel_context, operation.ui};

    const auto combined_cancel = [](void* value) -> bool {
        auto& state = *static_cast<CancelBridge*>(value);
        return (state.manager_check &&
                state.manager_check(state.manager_context)) ||
               copy_cancel_check(state.ui);
    };

    return mtp_explorer::execute_file_copy_task(
        operation.task, queued_copy_progress, &bridge,
        combined_cancel, &cancel_bridge);
}

mtp_explorer::Status execute_ui_copy_queue(
    mtp_explorer::CompositeFileSystemProvider& provider,
    const std::string& source_root,
    const mtp_explorer::FileEntry& source_entry,
    const mtp_explorer::StorageRoot& destination_root,
    Ps5UsbMtpConnection& connection,
    SDL_Renderer* renderer, SDL_Joystick* joystick,
    CopyUiContext& progress_state,
    std::size_t& completed_jobs, std::size_t& created_directories,
    std::size_t& failed_jobs, std::size_t& skipped_jobs) {
    completed_jobs = 0;
    created_directories = 0;
    failed_jobs = 0;
    skipped_jobs = 0;
    if (source_root.empty() || !destination_root.writable ||
        source_root == destination_root.id) {
        return mtp_explorer::Status::failure(
            mtp_explorer::ErrorCode::InvalidArgument,
            "Invalid source or destination root");
    }

    struct UiCopySpec {
        mtp_explorer::FileEntry source_entry;
        std::string source_path;
        std::string destination_directory;
        std::string destination_name;
    };
    std::vector<UiCopySpec> specs;
    std::vector<std::string> directories_to_create;
    std::string completion_warning;
    const auto capture_warning = [&completion_warning](
        const mtp_explorer::Status& status) {
        if (status.code != mtp_explorer::ErrorCode::CompletedWithWarning) return;
        if (!completion_warning.empty()) completion_warning += "; ";
        completion_warning += status.message;
    };

    if (source_entry.kind == mtp_explorer::EntryKind::File) {
        if (!source_entry.size_known || !source_entry.readable)
            return mtp_explorer::Status::failure(
                mtp_explorer::ErrorCode::InvalidArgument,
                "Selected source file is unreadable or has unknown size");
        std::vector<mtp_explorer::FileEntry> destination_entries;
        mtp_explorer::Status listed = provider.list_directory(
            destination_root.id, "", destination_entries);
        if (!listed.ok()) return listed;
        std::vector<std::string> existing_paths;
        existing_paths.reserve(destination_entries.size());
        for (const auto& entry : destination_entries)
            existing_paths.push_back(entry.path);
        mtp_explorer::FileCopyPlan plan;
        mtp_explorer::Status planned = mtp_explorer::plan_file_copy(
            source_entry, destination_root.writable, "", existing_paths,
            mtp_explorer::CopyConflictPolicy::Rename, plan);
        if (!planned.ok()) return planned;
        specs.push_back({source_entry, source_entry.path, "",
                         plan.destination_relative_path});
    } else if (source_entry.kind == mtp_explorer::EntryKind::Directory) {
        mtp_explorer::DirectoryCopyLimits limits;
        limits.maximum_depth = 32;
        limits.maximum_entries = 4096;
        limits.maximum_file_jobs = 256;
        mtp_explorer::DirectoryCopyPlan plan;
        mtp_explorer::Status planned = mtp_explorer::plan_directory_copy(
            provider, source_root, source_entry.path,
            provider, destination_root.id, destination_root.writable,
            "", limits, plan);
        if (!planned.ok()) return planned;
        skipped_jobs = plan.skipped_entries;
        directories_to_create = plan.destination_directories;
        specs.reserve(plan.files.size());
        for (const auto& file : plan.files) {
            mtp_explorer::FileCopyTaskContext mapped_task;
            const mtp_explorer::Status mapped =
                mtp_explorer::make_directory_copy_task_context(
                    file, provider, source_root, provider, destination_root.id,
                    destination_root.writable, mapped_task);
            if (!mapped.ok()) return mapped;
            specs.push_back({mapped_task.source_entry,
                             mapped_task.source_relative_path,
                             mapped_task.destination_directory,
                             mapped_task.source_entry.name});
        }
    } else {
        return mtp_explorer::Status::failure(
            mtp_explorer::ErrorCode::InvalidArgument,
            "Only files or directories can be copied");
    }

    progress_state.renderer = renderer;
    progress_state.joystick = joystick;
    progress_state.cancelled = false;

    // The complete tree and all file names are preflighted before mutation.
    // Create parent-first directories before any file job can target them.
    for (const auto& directory : directories_to_create) {
        if (copy_cancel_check(&progress_state))
            return mtp_explorer::Status::failure(
                mtp_explorer::ErrorCode::Cancelled,
                "Folder copy cancelled during destination directory creation");
        const mtp_explorer::Status created =
            provider.create_directory(destination_root.id, directory);
        if (!created.ok()) {
            ++failed_jobs;
            return created;
        }
        capture_warning(created);
        ++created_directories;
    }
    if (specs.empty())
        return completion_warning.empty()
            ? mtp_explorer::Status::success()
            : mtp_explorer::Status::completed_with_warning(completion_warning);

    std::vector<mtp_explorer::FileCopyTaskContext> tasks;
    tasks.reserve(specs.size());
    for (const auto& spec : specs) {
        mtp_explorer::FileCopyTaskContext task;
        task.source_provider = &provider;
        task.source_root_id = source_root;
        task.source_relative_path = spec.source_path;
        task.source_entry = spec.source_entry;
        // The planner-selected name is now the task's destination basename.
        // The atomic writer still rejects any race-time collision.
        task.source_entry.name = spec.destination_name;
        task.destination_provider = &provider;
        task.destination_root_id = destination_root.id;
        task.destination_root_writable = destination_root.writable;
        task.destination_directory = spec.destination_directory;
        task.conflict_policy = mtp_explorer::CopyConflictPolicy::Rename;
        tasks.push_back(std::move(task));
    }

    mtp_explorer::TransferManager manager(transfer_clock_ms);
    std::vector<QueuedCopyOperationContext> operations;
    operations.reserve(tasks.size());
    for (std::size_t i = 0; i < tasks.size(); ++i) {
        QueuedCopyOperationContext operation;
        operation.task = &tasks[i];
        operation.ui = &progress_state;
        operation.manager = &manager;
        operation.ordinal = i + 1;
        operation.total_jobs = tasks.size();
        operation.display_name = tasks[i].source_entry.name;
        operations.push_back(std::move(operation));
    }

    for (std::size_t i = 0; i < tasks.size(); ++i) {
        const std::string source = source_root + ":" + tasks[i].source_relative_path;
        const std::string destination = destination_root.id + ":" +
            (tasks[i].destination_directory.empty()
                ? tasks[i].source_entry.name
                : tasks[i].destination_directory + "/" + tasks[i].source_entry.name);
        mtp_explorer::TransferId id = 0;
        mtp_explorer::Status queued = manager.enqueue(
            source, destination, tasks[i].source_entry.size_bytes,
            execute_queued_file_copy, &operations[i], id);
        if (!queued.ok()) return queued;
    }

    while (manager.queue().pending_count() != 0) {
        mtp_explorer::TransferId id = 0;
        mtp_explorer::Status status = manager.run_next(id);
        if (status.ok()) {
            capture_warning(status);
            ++completed_jobs;
        } else if (status.code == mtp_explorer::ErrorCode::Cancelled) {
            for (const auto& item : manager.queue().items()) {
                if (item.job.state() == mtp_explorer::TransferState::Pending)
                    (void)manager.cancel(item.id);
            }
            return status;
        } else {
            ++failed_jobs;
            // A poisoned MTP session cannot safely execute subsequent jobs.
            if (connection.session.poisoned) {
                for (const auto& item : manager.queue().items()) {
                    if (item.job.state() == mtp_explorer::TransferState::Pending)
                        (void)manager.cancel(item.id);
                }
                return status;
            }
        }
    }
    return completion_warning.empty()
        ? mtp_explorer::Status::success()
        : mtp_explorer::Status::completed_with_warning(completion_warning);
}

bool next_writable_destination(const std::vector<mtp_explorer::StorageRoot>& roots,
                               const std::string& source_root,
                               std::size_t current, int direction,
                               std::size_t& selected) {
    if (roots.empty()) return false;
    for (std::size_t step = 0; step < roots.size(); ++step) {
        const std::size_t candidate = direction < 0
            ? (current + roots.size() - ((step + 1) % roots.size())) % roots.size()
            : (current + step + 1) % roots.size();
        if (roots[candidate].id != source_root && roots[candidate].writable) {
            selected = candidate;
            return true;
        }
    }
    return false;
}

void apply_action(
    mtp_explorer::BrowserAction action,
    bool& root_view, bool& copy_mode,
    std::size_t& root_selection, std::size_t& copy_destination_index,
    std::string& copy_source_root,
    mtp_explorer::FileEntry& copy_source_entry,
    mtp_explorer::FileBrowserModel& model,
    mtp_explorer::CompositeFileSystemProvider* provider,
    Ps5UsbMtpConnection& connection,
    std::unique_ptr<mtp_explorer::MtpWireFileSystemProvider>& phone_provider,
    mtp_explorer::PosixFileSystemProvider* ps5_provider,
    std::unique_ptr<mtp_explorer::CompositeFileSystemProvider>& composite,
    bool& pending_cleanup_confirmation,
    SDL_Renderer* renderer, SDL_Joystick* joystick,
    std::string& status_message, bool& running) {
    if (action == mtp_explorer::BrowserAction::Refresh) {
        if (phone_provider && phone_provider->pending_cleanup_confirmation_required()) {
            pending_cleanup_confirmation = true;
            status_message = "UPLOAD RECOVERY RECORD NEEDS REVIEW - VERIFY DEVICE; CROSS TO DELETE, CIRCLE TO SKIP";
            return;
        }
        if (copy_mode) {
            copy_mode = false;
            status_message = "COPY CANCELLED";
            return;
        }
        if (!provider || !connection.connected) {
            (void)connect_mtp(connection, phone_provider, ps5_provider,
                              composite, model, pending_cleanup_confirmation,
                              status_message);
            root_view = true;
            root_selection = 0;
            return;
        }
        const mtp_explorer::Status status = root_view
            ? model.load_roots(*provider) : model.refresh(*provider);
        status_message = status.ok() ? "REFRESH COMPLETE" : "REFRESH FAILED - " + status.message;
        if (!status.ok() && connection.connected && connection.session.poisoned) {
            // A failed transaction poisoned the USB/MTP stream. Release the
            // old endpoint ownership now; the next Refresh performs a new scan.
            ps5_usb_mtp_connection_lost(&connection);
            rebuild_composite_provider(nullptr, ps5_provider, composite);
            model = mtp_explorer::FileBrowserModel{};
            if (composite) (void)model.load_roots(*composite);
            root_view = true;
            root_selection = 0;
            status_message = "ANDROID MTP CONNECTION LOST - PRESS REFRESH TO RECONNECT; PS5 STORAGE REMAINS AVAILABLE";
        }
        return;
    }

    if (action == mtp_explorer::BrowserAction::Back) {
        if (pending_cleanup_confirmation) {
            pending_cleanup_confirmation = false;
            status_message = "CLEANUP SKIPPED - PARTIAL REMOTE OBJECT REMAINS HIDDEN; NEW PHONE UPLOADS ARE BLOCKED";
            return;
        }
        if (copy_mode) {
            copy_mode = false;
            status_message = "COPY CANCELLED";
            return;
        }
        if (root_view) {
            running = false;
            return;
        }
        if (!provider) {
            root_view = true;
            return;
        }
        if (!model.current_path().empty()) {
            const mtp_explorer::Status status = model.go_up(*provider);
            status_message = status.ok() ? "PARENT DIRECTORY" : "BACK FAILED - " + status.message;
            if (status.ok() && model.current_path().empty()) root_view = true;
        } else {
            root_view = true;
            root_selection = 0;
            (void)model.load_roots(*provider);
        }
        return;
    }

    if (action == mtp_explorer::BrowserAction::MoveUp ||
        action == mtp_explorer::BrowserAction::MoveDown) {
        const int delta = action == mtp_explorer::BrowserAction::MoveUp ? -1 : 1;
        if (copy_mode) {
            std::size_t next = copy_destination_index;
            if (provider && next_writable_destination(
                    model.roots(), copy_source_root, copy_destination_index,
                    delta, next))
                copy_destination_index = next;
        } else if (root_view) {
            const std::size_t count = model.roots().size();
            if (count) {
                if (delta < 0 && root_selection > 0) --root_selection;
                if (delta > 0 && root_selection + 1 < count) ++root_selection;
            }
        } else {
            (void)model.move_selection(delta);
        }
        return;
    }

    if (action == mtp_explorer::BrowserAction::Copy) {
        if (copy_mode || root_view || !provider) return;
        const mtp_explorer::FileEntry* selected = model.selected_entry();
        if (!selected) return;
        if (selected->kind != mtp_explorer::EntryKind::File &&
            selected->kind != mtp_explorer::EntryKind::Directory) {
            status_message = "SELECT A FILE OR FOLDER TO COPY";
            return;
        }
        copy_source_root = model.current_root_id();
        copy_source_entry = *selected;
        copy_mode = true;
        if (!next_writable_destination(model.roots(), copy_source_root,
                                       model.roots().empty() ? 0 : model.roots().size() - 1,
                                       1, copy_destination_index)) {
            copy_mode = false;
            status_message = "NO WRITABLE DESTINATION ROOT IS AVAILABLE";
            return;
        }
        status_message = selected->kind == mtp_explorer::EntryKind::Directory
            ? "RECURSIVE FOLDER COPY - SELECT DESTINATION"
            : "SELECT DESTINATION - CROSS COPY - CIRCLE CANCEL";
        return;
    }

    if (action == mtp_explorer::BrowserAction::Confirm) {
        if (pending_cleanup_confirmation && phone_provider &&
            phone_provider->has_pending_upload_cleanup()) {
            phone_provider->authorize_pending_upload_cleanup();
            const mtp_explorer::Status cleanup =
                phone_provider->retry_pending_upload_cleanup();
            if (!cleanup.ok()) {
                status_message = "INCOMPLETE UPLOAD CLEANUP FAILED - " + cleanup.message;
                return;
            }
            pending_cleanup_confirmation = false;
            status_message = "INCOMPLETE REMOTE OBJECT CLEANED AFTER SAME-DEVICE CONFIRMATION";
            if (provider) (void)model.load_roots(*provider);
            return;
        }
        if (!provider) {
            status_message = "NO STORAGE PROVIDER AVAILABLE";
            return;
        }
        if (copy_mode) {
            if (copy_destination_index >= model.roots().size()) {
                status_message = "NO DESTINATION SELECTED";
                copy_mode = false;
                return;
            }
            const auto destination = model.roots()[copy_destination_index];
            CopyUiContext progress_state{};
            std::size_t completed_jobs = 0;
            std::size_t created_directories = 0;
            std::size_t failed_jobs = 0;
            std::size_t skipped_jobs = 0;
            const mtp_explorer::Status status = execute_ui_copy_queue(
                *provider, copy_source_root, copy_source_entry, destination,
                connection, renderer, joystick, progress_state,
                completed_jobs, created_directories, failed_jobs, skipped_jobs);
            copy_mode = false;
            if (!status.ok()) {
                if (connection.session.poisoned) {
                    ps5_usb_mtp_connection_lost(&connection);
                    pending_cleanup_confirmation = false;
                    rebuild_composite_provider(nullptr, ps5_provider, composite);
                    model = mtp_explorer::FileBrowserModel{};
                    if (composite) (void)model.load_roots(*composite);
                    root_view = true;
                    root_selection = 0;
                    status_message = "MTP SESSION INTERRUPTED - PRESS OPTIONS TO RECONNECT; INCOMPLETE UPLOAD CLEANUP WILL BE RETRIED";
                } else {
                    status_message = status.code == mtp_explorer::ErrorCode::Cancelled
                        ? "COPY CANCELLED - " + std::to_string(completed_jobs) +
                          " FILES COPIED / " + std::to_string(created_directories) +
                          " DIRECTORIES CREATED"
                        : "COPY FAILED - " + std::to_string(completed_jobs) +
                          " FILES COPIED / " + std::to_string(created_directories) +
                          " DIRECTORIES CREATED / " + status.message;
                }
                return;
            }
            status_message = "COPY FINISHED - " +
                std::to_string(completed_jobs) + " FILES / " +
                std::to_string(created_directories) + " DIRECTORIES CREATED / " +
                std::to_string(skipped_jobs) + " SKIPPED / " +
                std::to_string(failed_jobs) + " FAILED TO " +
                destination.display_name;
            if (status.code == mtp_explorer::ErrorCode::CompletedWithWarning)
                status_message += " / WARNING: " + status.message;
            (void)model.refresh(*provider);
            return;
        }
        if (root_view) {
            if (root_selection >= model.roots().size()) return;
            const auto& root = model.roots()[root_selection];
            const mtp_explorer::Status status = model.open_root(*provider, root.id);
            status_message = status.ok() ? "OPENED " + root.display_name
                                         : "OPEN FAILED - " + status.message;
            if (status.ok()) root_view = false;
            return;
        }
        const mtp_explorer::FileEntry* selected = model.selected_entry();
        if (!selected) return;
        if (selected->kind == mtp_explorer::EntryKind::Directory) {
            const mtp_explorer::Status status = model.enter_selected_directory(*provider);
            status_message = status.ok() ? "OPENED DIRECTORY"
                                         : "OPEN FAILED - " + status.message;
        } else if (selected->kind == mtp_explorer::EntryKind::File) {
            status_message = "FILE SELECTED - PRESS SQUARE TO COPY TO ANOTHER STORAGE";
        } else {
            status_message = "METADATA UNAVAILABLE - ITEM CANNOT BE OPENED";
        }
    }
}

void render_ui(SDL_Renderer* renderer, const mtp_explorer::FileBrowserModel& model,
               bool root_view, bool copy_mode,
               std::size_t root_selection, std::size_t copy_destination_index,
               const std::string& copy_source_root,
               const std::string& copy_source_name,
               const std::string& status_message, bool controller_connected,
               const mtp_explorer::RuntimeCapabilities& runtime_capabilities) {
    const SDL_Color background{12, 18, 30, 255};
    const SDL_Color panel{23, 33, 49, 255};
    const SDL_Color accent{35, 105, 170, 255};
    const SDL_Color selected{32, 70, 110, 255};
    const SDL_Color white{235, 242, 250, 255};
    const SDL_Color muted{145, 164, 185, 255};
    const SDL_Color warning{255, 196, 90, 255};

    SDL_SetRenderDrawColor(renderer, background.r, background.g, background.b, background.a);
    SDL_RenderClear(renderer);
    fill_rect(renderer, 0, 0, kScreenWidth, 92, panel);
    fill_rect(renderer, 0, 88, kScreenWidth, 4, accent);
    draw_text(renderer, 36, 24, "PS5 MTP EXPLORER", 4, white, 36);
    draw_text(renderer, 38, 116,
              copy_mode ? ("COPY TO STORAGE - " + copy_source_name) :
                  (root_view ? "AVAILABLE STORAGE ROOTS" :
                   ("PATH: " + model.current_path())),
              2, white, 100);
    draw_text(renderer, 38, 150, status_message, 2, warning, 120);
    draw_text(renderer, 38, 184,
              controller_connected ? "DUALSENSE CONNECTED" : "KEYBOARD FALLBACK",
              1, muted, 60);
    const std::string runtime_line = !runtime_capabilities.input_valid
        ? "RUNTIME CHECK INVALID - STORAGE CAPABILITY COUNTS INCONSISTENT"
        : "RUNTIME VIDEO " + std::string(runtime_capabilities.can_render ? "OK" : "NO") +
          " MTP " + (runtime_capabilities.can_browse_phone ? "OK" : "NO") +
          " SPOOL " + (runtime_capabilities.temporary_spool_available ? "OK" : "NO") +
          " ROOTS " + std::to_string(runtime_capabilities.discovered_roots) +
          " WRITABLE " + std::to_string(runtime_capabilities.writable_roots) +
          " PHONE>PS5 " + (runtime_capabilities.can_attempt_phone_to_ps5 ? "READY" : "NO") +
          " PS5>PHONE " + (runtime_capabilities.can_attempt_ps5_to_phone ? "READY" : "NO");
    draw_text(renderer, 38, 204, runtime_line, 1, muted, 180);

    fill_rect(renderer, 24, 220, kScreenWidth - 48, 760, panel);
    const int first_y = 246;
    const int visible_rows = 14;

    if (root_view || copy_mode) {
        const auto& roots = model.roots();
        const std::size_t active_root = copy_mode
            ? copy_destination_index : root_selection;
        for (std::size_t i = 0; i < roots.size() && i < visible_rows; ++i) {
            const int y = first_y + static_cast<int>(i) * kRowHeight;
            if (i == active_root)
                fill_rect(renderer, 34, y - 6, kScreenWidth - 68, 42, selected);
            const char* access = roots[i].id == copy_source_root && copy_mode
                ? "SOURCE" : (roots[i].writable ? "R/W" : "READ ONLY");
            const std::string line = "[" + std::to_string(i + 1) + "] " +
                clipped(roots[i].display_name, 52) + "  " + access;
            draw_text(renderer, 52, y, line, 2, i == active_root ? white : muted, 130);
        }
        if (roots.empty())
            draw_text(renderer, 52, first_y, "NO STORAGE ROOTS - PRESS OPTIONS TO RETRY",
                      2, warning, 80);
    } else {
        const auto& entries = model.entries();
        const std::size_t selected_index = model.selected_index();
        const std::size_t first = selected_index > 7 ? selected_index - 7 : 0;
        for (std::size_t row = 0; row < visible_rows; ++row) {
            const std::size_t index = first + row;
            if (index >= entries.size()) break;
            const auto& entry = entries[index];
            const int y = first_y + static_cast<int>(row) * kRowHeight;
            if (index == selected_index)
                fill_rect(renderer, 34, y - 6, kScreenWidth - 68, 42, selected);
            const char* type = entry.kind == mtp_explorer::EntryKind::Directory ? "[DIR]" :
                               entry.kind == mtp_explorer::EntryKind::File ? "[FILE]" : "[?]";
            std::string line = std::string(type) + " " + clipped(entry.name, 52);
            if (entry.kind == mtp_explorer::EntryKind::File) {
                line += entry.size_known ? "  " + std::to_string(entry.size_bytes) + " B"
                                         : "  SIZE ?";
            }
            draw_text(renderer, 52, y, line, 2,
                      index == selected_index ? white : muted, 135);
        }
        if (entries.empty())
            draw_text(renderer, 52, first_y, "EMPTY DIRECTORY", 2, muted, 50);
        draw_text(renderer, 52, 930,
                  std::to_string(entries.size()) + " ITEMS  SELECTED " +
                  std::to_string(entries.empty() ? 0 : selected_index + 1),
                  1, muted, 80);
    }

    fill_rect(renderer, 0, 1000, kScreenWidth, 80, panel);
    const std::string footer = copy_mode
        ? "UP DOWN DESTINATION   CROSS COPY   CIRCLE CANCEL"
        : (root_view
            ? "UP DOWN SELECT   CROSS OPEN   CIRCLE EXIT   OPTIONS REFRESH"
            : "UP DOWN MOVE   CROSS OPEN   SQUARE COPY   CIRCLE BACK   OPTIONS REFRESH");
    draw_text(renderer, 34, 1024, footer, 2, white, 110);
    SDL_RenderPresent(renderer);
}
}

int main(int, char**) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) != 0)
        return 20;

    SDL_JoystickEventState(SDL_ENABLE);
    SDL_Window* window = SDL_CreateWindow(
        "PS5 MTP Explorer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        kScreenWidth, kScreenHeight, SDL_WINDOW_SHOWN);
    if (!window) {
        SDL_Quit();
        return 21;
    }
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) {
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 22;
    }

    SDL_Joystick* joystick = nullptr;
    if (SDL_NumJoysticks() > 0) joystick = SDL_JoystickOpen(0);
    bool controller_connected = joystick != nullptr;

    Ps5UsbMtpConnection connection{};
    std::string status_message = "CONNECTING TO ANDROID MTP...";
    std::string local_status_message;
    Ps5StorageRootRegistry root_registry;
    (void)root_registry.discover();
    std::unique_ptr<mtp_explorer::PosixFileSystemProvider> ps5_provider;
    if (!root_registry.configs().empty()) {
        const mtp_explorer::Status local_status =
            mtp_explorer::PosixFileSystemProvider::create(
                root_registry.configs(), ps5_provider);
        if (!local_status.ok())
            local_status_message = "PS5 STORAGE INIT FAILED - " + local_status.message;
    }

    std::unique_ptr<mtp_explorer::PendingUploadJournal> durable_upload_journal;
    for (const auto& root : root_registry.configs()) {
        if (root.id == "data" && root.writable) {
            durable_upload_journal.reset(
                new mtp_explorer::PendingUploadJournal(root.root_directory_fd));
            if (durable_upload_journal->available())
                upload_journal = durable_upload_journal.get();
            break;
        }
    }
    if (!upload_journal)
        local_status_message = "DURABLE UPLOAD RECOVERY STORAGE UNAVAILABLE - PHONE UPLOADS WILL BE DISABLED";

    std::unique_ptr<mtp_explorer::MtpWireFileSystemProvider> phone_provider;
    std::unique_ptr<mtp_explorer::CompositeFileSystemProvider> composite;
    rebuild_composite_provider(nullptr, ps5_provider.get(), composite);
    mtp_explorer::FileBrowserModel model;
    if (composite) (void)model.load_roots(*composite);
    bool root_view = true;
    bool copy_mode = false;
    bool pending_cleanup_confirmation = false;
    std::size_t root_selection = 0;
    std::size_t copy_destination_index = 0;
    std::string copy_source_root;
    mtp_explorer::FileEntry copy_source_entry{};
    bool running = true;

    (void)connect_mtp(connection, phone_provider, ps5_provider.get(),
                      composite, model, pending_cleanup_confirmation,
                      status_message);
    if (!local_status_message.empty())
        status_message += " | " + local_status_message;

    mtp_explorer::RuntimeProbeInput runtime_input{};
    runtime_input.video_initialized = (SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) != 0;
    runtime_input.controller_connected = controller_connected;
    runtime_input.mtp_connected = connection.connected != 0;
    runtime_input.temporary_spool_available = mtp_explorer::probe_temporary_spool();
    runtime_input.discovered_roots = root_registry.configs().size();
    for (const auto& root : root_registry.configs()) {
        if (root.writable) ++runtime_input.writable_roots;
    }
    mtp_explorer::RuntimeCapabilities runtime_capabilities =
        mtp_explorer::evaluate_runtime_capabilities(runtime_input);

    const mtp_explorer::BrowserButtonBindings bindings{1u, 2u, 4u, 8u, 16u, 32u};
    std::uint32_t previous_buttons = 0;

    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = false;
            if (event.type == SDL_JOYDEVICEADDED && !joystick)
                joystick = SDL_JoystickOpen(event.jdevice.which);
            if (event.type == SDL_JOYDEVICEREMOVED && joystick &&
                SDL_JoystickInstanceID(joystick) == event.jdevice.which) {
                SDL_JoystickClose(joystick);
                joystick = nullptr;
            }
        }
        controller_connected = joystick != nullptr;

        SDL_JoystickUpdate();
        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        std::uint32_t current_buttons = 0;
        if (joystick) {
            if (SDL_JoystickNumButtons(joystick) > 11 && SDL_JoystickGetButton(joystick, 11)) current_buttons |= 1u;
            if (SDL_JoystickNumButtons(joystick) > 12 && SDL_JoystickGetButton(joystick, 12)) current_buttons |= 2u;
            if (SDL_JoystickNumButtons(joystick) > 0 && SDL_JoystickGetButton(joystick, 0)) current_buttons |= 4u;
            if (SDL_JoystickNumButtons(joystick) > 1 && SDL_JoystickGetButton(joystick, 1)) current_buttons |= 8u;
            if (SDL_JoystickNumButtons(joystick) > 2 && SDL_JoystickGetButton(joystick, 2)) current_buttons |= 32u;
            if (SDL_JoystickNumButtons(joystick) > 6 && SDL_JoystickGetButton(joystick, 6)) current_buttons |= 16u;
        }
        if (keys) {
            if (keys[SDL_SCANCODE_UP]) current_buttons |= 1u;
            if (keys[SDL_SCANCODE_DOWN]) current_buttons |= 2u;
            if (keys[SDL_SCANCODE_RETURN]) current_buttons |= 4u;
            if (keys[SDL_SCANCODE_ESCAPE]) current_buttons |= 8u;
            if (keys[SDL_SCANCODE_F5]) current_buttons |= 16u;
            if (keys[SDL_SCANCODE_SPACE]) current_buttons |= 32u;
        }

        mtp_explorer::BrowserAction action{};
        if (mtp_explorer::map_browser_button_press(
                current_buttons, previous_buttons, bindings, action)) {
            apply_action(action, root_view, copy_mode,
                         root_selection, copy_destination_index,
                         copy_source_root, copy_source_entry, model,
                         composite.get(), connection, phone_provider,
                         ps5_provider.get(), composite,
                         pending_cleanup_confirmation, renderer, joystick,
                         status_message, running);
            runtime_input.controller_connected = joystick != nullptr;
            runtime_input.mtp_connected = connection.connected != 0;
            runtime_capabilities =
                mtp_explorer::evaluate_runtime_capabilities(runtime_input);
        }
        previous_buttons = current_buttons;

        runtime_input.controller_connected = controller_connected;
        runtime_capabilities =
            mtp_explorer::evaluate_runtime_capabilities(runtime_input);
        render_ui(renderer, model, root_view, copy_mode,
                  root_selection, copy_destination_index,
                  copy_source_root, copy_source_entry.name,
                  status_message, controller_connected, runtime_capabilities);
        SDL_Delay(16);
    }

    best_effort_cleanup_before_exit(connection, phone_provider.get());
    composite.reset();
    phone_provider.reset();
    if (connection.connected)
        (void)ps5_usb_mtp_connection_close(&connection);
    ps5_provider.reset();
    if (joystick) SDL_JoystickClose(joystick);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
