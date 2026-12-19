cmake_minimum_required(VERSION 3.16)
project(ps5_mtp_explorer_core VERSION 0.1.0 LANGUAGES CXX)

option(MTP_EXPLORER_BUILD_TESTS "Build platform-independent tests" ON)
option(MTP_EXPLORER_BUILD_PS5_POSIX_PROBE "Build the PS5Dev SDK POSIX API compile/link probe (requires the PS5Dev toolchain)" OFF)
option(MTP_EXPLORER_BUILD_PS5_PAYLOAD_CORE "Build and link the complete C++ core with ps5-payload-dev SDK/libc++" OFF)
option(MTP_EXPLORER_BUILD_PS5_GUI "Build the SDL2 DualSense-driven PS5 MTP browser UI" OFF)
set(PS5_SDL_SOURCE "" CACHE PATH "Path to the ps5-payload-dev SDL fork source tree")

# Host suite covers provider-neutral file operations, conflict planning, and streaming copy integration.

add_library(mtp_explorer_core
    src/core/transfer_job.cpp
    src/core/transfer_queue.cpp
    src/core/transfer_rate_meter.cpp
    src/core/runtime_compatibility.cpp
    src/core/transfer_queue_view.cpp
    src/core/transfer_coordinator.cpp
    src/core/transfer_manager.cpp
    src/core/file_transfer.cpp
    src/core/file_operations.cpp
    src/core/file_copy_service.cpp
    src/core/directory_copy_planner.cpp
    src/core/mtp_file_transfer.cpp
    src/core/file_browser_model.cpp
    src/core/storage_roots.cpp
    src/core/controller_browser.cpp
    src/core/safe_path.cpp
    src/core/posix_rooted_fs.cpp
    src/core/posix_filesystem_provider.cpp
    src/core/composite_filesystem_provider.cpp
    src/core/mtp_container.cpp
    src/core/mtp_command.cpp
    src/core/mtp_response.cpp
    src/core/mtp_dataset_reader.cpp
    src/core/mtp_transport_io.cpp
    src/core/mtp_usb_descriptor.cpp
    src/core/mtp_usb_descriptor_raw.cpp
    src/core/mtp_usb_fs_transport.cpp
    src/core/mtp_wire_session.cpp
    src/core/mtp_wire_browse.cpp
    src/core/mtp_wire_browser.cpp
    src/core/mtp_wire_file_system_provider.cpp
    src/core/pending_upload_journal.cpp
    src/core/mtp_session.cpp
    src/core/mtp_device_info.cpp
    src/core/mtp_storage_info.cpp
    src/core/mtp_object_info.cpp
    src/core/mtp_object_info_upload.cpp
)
target_include_directories(mtp_explorer_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_features(mtp_explorer_core PUBLIC cxx_std_17)

if(MTP_EXPLORER_BUILD_PS5_PAYLOAD_CORE)
    add_executable(ps5_payload_core_link_probe
        tests/ps5_payload_core_link_probe.cpp
        platform/ps5/ps5_usb_fs_bulk.cpp
        platform/ps5/ps5_usb_mtp_device.cpp
        platform/ps5/ps5_usb_mtp_connection.cpp
    )
    target_include_directories(ps5_payload_core_link_probe PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/platform/ps5
    )
    # Force every core translation unit into the final ELF so this validates
    # both C++ STL linking and the POSIX/stdio symbols used by the providers.
    target_link_libraries(ps5_payload_core_link_probe PRIVATE
        "-Wl,--whole-archive"
        mtp_explorer_core
        "-Wl,--no-whole-archive"
    )

    add_executable(ps5_mtp_diagnostic_payload
        platform/ps5/ps5_mtp_diagnostic_payload.cpp
        platform/ps5/ps5_usb_fs_bulk.cpp
        platform/ps5/ps5_usb_mtp_device.cpp
        platform/ps5/ps5_usb_mtp_connection.cpp
    )
    set_target_properties(ps5_mtp_diagnostic_payload PROPERTIES SUFFIX ".elf")
    target_include_directories(ps5_mtp_diagnostic_payload PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/platform/ps5
    )
    target_link_libraries(ps5_mtp_diagnostic_payload PRIVATE
        "-Wl,--whole-archive"
        mtp_explorer_core
        "-Wl,--no-whole-archive"
    )
endif()

if(MTP_EXPLORER_BUILD_PS5_GUI)
    if(NOT PS5_SDL_SOURCE OR NOT EXISTS "${PS5_SDL_SOURCE}/CMakeLists.txt")
        message(FATAL_ERROR "MTP_EXPLORER_BUILD_PS5_GUI requires PS5_SDL_SOURCE")
    endif()

    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_VIDEO ON CACHE BOOL "" FORCE)
    set(SDL_JOYSTICK ON CACHE BOOL "" FORCE)
    set(SDL_FILESYSTEM ON CACHE BOOL "" FORCE)
    set(SDL_TIMERS ON CACHE BOOL "" FORCE)
    set(SDL_MISC ON CACHE BOOL "" FORCE)
    set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
    set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
    set(SDL_POWER OFF CACHE BOOL "" FORCE)
    set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
    set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
    set(SDL2_DISABLE_SDL2MAIN OFF CACHE BOOL "" FORCE)

    add_subdirectory(${PS5_SDL_SOURCE} ${CMAKE_BINARY_DIR}/ps5-sdl)

    add_executable(ps5_mtp_explorer_gui
        platform/ps5/ps5_mtp_explorer_gui.cpp
        platform/ps5/ps5_usb_fs_bulk.cpp
        platform/ps5/ps5_usb_mtp_device.cpp
        platform/ps5/ps5_usb_mtp_connection.cpp
        platform/ps5/ps5_storage_root_registry.cpp
    )
    set_target_properties(ps5_mtp_explorer_gui PROPERTIES SUFFIX ".elf")
    target_include_directories(ps5_mtp_explorer_gui PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/platform/ps5
    )
    target_link_libraries(ps5_mtp_explorer_gui PRIVATE
        SDL2main
        SDL2-static
        "-Wl,--whole-archive"
        mtp_explorer_core
        "-Wl,--no-whole-archive"
    )
endif()

if(MTP_EXPLORER_BUILD_PS5_POSIX_PROBE)
    if(NOT DEFINED ENV{PS5SDK})
        message(FATAL_ERROR "PS5SDK must point to a built PS5Dev/PS5SDK checkout")
    endif()

    # Compile the SDK's raw USB host ioctl ABI declarations without STL.
    # This proves header/toolchain compatibility only, not device-node or runtime support.
    add_executable(ps5_sdk_usb_ioctl_probe
        tests/ps5_sdk_usb_ioctl_probe.cpp
        platform/ps5/ps5_usb_fs_bulk.cpp
        platform/ps5/ps5_usb_mtp_device.cpp
        platform/ps5/ps5_usb_mtp_connection.cpp
        src/core/mtp_usb_descriptor_raw.cpp
        src/core/mtp_wire_session.cpp
        src/core/mtp_wire_browse.cpp
        src/core/mtp_wire_browser.cpp
        src/core/mtp_dataset_reader.cpp
        src/core/mtp_container.cpp
        src/core/mtp_command.cpp
        src/core/mtp_response.cpp
    )
    target_include_directories(ps5_sdk_usb_ioctl_probe PRIVATE
        "$ENV{PS5SDK}"
        "$ENV{PS5SDK}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/platform/ps5"
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_compile_options(ps5_sdk_usb_ioctl_probe PRIVATE -fno-exceptions -fno-rtti)
    target_link_directories(ps5_sdk_usb_ioctl_probe PRIVATE "$ENV{PS5SDK}/lib")
    target_link_libraries(ps5_sdk_usb_ioctl_probe PRIVATE ps5sdk_crt)

    add_executable(ps5_sdk_posix_probe tests/ps5_sdk_posix_probe.cpp)
    target_include_directories(ps5_sdk_posix_probe PRIVATE
        "$ENV{PS5SDK}"
        "$ENV{PS5SDK}/include"
    )
    target_link_directories(ps5_sdk_posix_probe PRIVATE "$ENV{PS5SDK}/lib")
    target_link_libraries(ps5_sdk_posix_probe PRIVATE ps5sdk_crt)

    # This target compiles the real MTP wire-header codec, not a duplicate probe
    # implementation. It deliberately uses only C headers and no C++ STL.
    add_executable(ps5_sdk_mtp_container_probe
        tests/ps5_sdk_mtp_container_probe.cpp
        src/core/mtp_container.cpp
    )
    target_include_directories(ps5_sdk_mtp_container_probe PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        "$ENV{PS5SDK}"
        "$ENV{PS5SDK}/include"
    )
    target_link_directories(ps5_sdk_mtp_container_probe PRIVATE "$ENV{PS5SDK}/lib")
    target_link_libraries(ps5_sdk_mtp_container_probe PRIVATE ps5sdk_crt)

    # MTP command encoding is independently compiled without C++ STL.
    add_executable(ps5_sdk_mtp_command_probe
        tests/ps5_sdk_mtp_command_probe.cpp
        src/core/mtp_container.cpp
        src/core/mtp_command.cpp
    )
    target_include_directories(ps5_sdk_mtp_command_probe PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        "$ENV{PS5SDK}"
        "$ENV{PS5SDK}/include"
    )
    target_link_directories(ps5_sdk_mtp_command_probe PRIVATE "$ENV{PS5SDK}/lib")
    target_link_libraries(ps5_sdk_mtp_command_probe PRIVATE ps5sdk_crt)

    # MTP response parsing is independently compiled without C++ STL.
    add_executable(ps5_sdk_mtp_response_probe
        tests/ps5_sdk_mtp_response_probe.cpp
        src/core/mtp_container.cpp
        src/core/mtp_response.cpp
    )
    target_include_directories(ps5_sdk_mtp_response_probe PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        "$ENV{PS5SDK}"
        "$ENV{PS5SDK}/include"
    )
    target_link_directories(ps5_sdk_mtp_response_probe PRIVATE "$ENV{PS5SDK}/lib")
    target_link_libraries(ps5_sdk_mtp_response_probe PRIVATE ps5sdk_crt)

    # Bounded MTP dataset decoding is independently compiled without C++ STL.
    add_executable(ps5_sdk_mtp_dataset_reader_probe
        tests/ps5_sdk_mtp_dataset_reader_probe.cpp
        src/core/mtp_dataset_reader.cpp
    )
    target_include_directories(ps5_sdk_mtp_dataset_reader_probe PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        "$ENV{PS5SDK}"
        "$ENV{PS5SDK}/include"
    )
    target_link_directories(ps5_sdk_mtp_dataset_reader_probe PRIVATE "$ENV{PS5SDK}/lib")
    target_link_libraries(ps5_sdk_mtp_dataset_reader_probe PRIVATE ps5sdk_crt)
endif()

if(MTP_EXPLORER_BUILD_TESTS)
    enable_testing()

    # Compile the production PS5 USB FS bulk adapter against a narrow ABI mock.
    # This exercises ioctl sequencing and cleanup on the host without pretending
    # to validate PS5 kernel/device-node runtime behavior.
    add_executable(ps5_usb_fs_bulk_test
        tests/ps5_usb_fs_bulk_test.cpp
        platform/ps5/ps5_usb_fs_bulk.cpp
    )
    target_include_directories(ps5_usb_fs_bulk_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/fakes
        ${CMAKE_CURRENT_SOURCE_DIR}/platform/ps5
    )
    target_compile_definitions(ps5_usb_fs_bulk_test PRIVATE MTP_EXPLORER_USB_FS_TESTING=1)
    add_test(NAME ps5_usb_fs_bulk_test COMMAND ps5_usb_fs_bulk_test)

    add_executable(transfer_job_test tests/transfer_job_test.cpp)
    target_link_libraries(transfer_job_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_job_test COMMAND transfer_job_test)

    add_executable(transfer_queue_test tests/transfer_queue_test.cpp)
    target_link_libraries(transfer_queue_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_queue_test COMMAND transfer_queue_test)

    add_executable(transfer_rate_meter_test tests/transfer_rate_meter_test.cpp)
    target_link_libraries(transfer_rate_meter_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_rate_meter_test COMMAND transfer_rate_meter_test)

    add_executable(runtime_compatibility_test tests/runtime_compatibility_test.cpp)
    target_link_libraries(runtime_compatibility_test PRIVATE mtp_explorer_core)
    add_test(NAME runtime_compatibility_test COMMAND runtime_compatibility_test)

    add_executable(transfer_queue_view_test tests/transfer_queue_view_test.cpp)
    target_link_libraries(transfer_queue_view_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_queue_view_test COMMAND transfer_queue_view_test)

    add_executable(transfer_coordinator_test tests/transfer_coordinator_test.cpp)
    target_link_libraries(transfer_coordinator_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_coordinator_test COMMAND transfer_coordinator_test)

    find_package(Threads REQUIRED)
    add_executable(transfer_manager_test tests/transfer_manager_test.cpp)
    target_link_libraries(transfer_manager_test PRIVATE mtp_explorer_core Threads::Threads)
    add_test(NAME transfer_manager_test COMMAND transfer_manager_test)

    add_executable(file_transfer_test tests/file_transfer_test.cpp)
    target_link_libraries(file_transfer_test PRIVATE mtp_explorer_core)
    add_test(NAME file_transfer_test COMMAND file_transfer_test)

    add_executable(file_operations_test tests/file_operations_test.cpp)
    target_link_libraries(file_operations_test PRIVATE mtp_explorer_core)
    add_test(NAME file_operations_test COMMAND file_operations_test)

    add_executable(file_copy_service_test tests/file_copy_service_test.cpp)
    target_link_libraries(file_copy_service_test PRIVATE mtp_explorer_core)
    add_test(NAME file_copy_service_test COMMAND file_copy_service_test)

    add_executable(directory_copy_planner_test tests/directory_copy_planner_test.cpp)
    target_link_libraries(directory_copy_planner_test PRIVATE mtp_explorer_core)
    add_test(NAME directory_copy_planner_test COMMAND directory_copy_planner_test)

    add_executable(directory_copy_execution_test tests/directory_copy_execution_test.cpp)
    target_link_libraries(directory_copy_execution_test PRIVATE mtp_explorer_core)
    add_test(NAME directory_copy_execution_test COMMAND directory_copy_execution_test)

    add_executable(mtp_file_transfer_test tests/mtp_file_transfer_test.cpp)
    target_link_libraries(mtp_file_transfer_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_file_transfer_test COMMAND mtp_file_transfer_test)

    add_executable(mtp_upload_bridge_test tests/mtp_upload_bridge_test.cpp)
    target_link_libraries(mtp_upload_bridge_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_upload_bridge_test COMMAND mtp_upload_bridge_test)

    add_executable(file_browser_model_test tests/file_browser_model_test.cpp)
    target_link_libraries(file_browser_model_test PRIVATE mtp_explorer_core)
    add_test(NAME file_browser_model_test COMMAND file_browser_model_test)

    add_executable(storage_roots_test tests/storage_roots_test.cpp)
    target_link_libraries(storage_roots_test PRIVATE mtp_explorer_core)
    add_test(NAME storage_roots_test COMMAND storage_roots_test)

    add_executable(safe_path_test tests/safe_path_test.cpp)
    target_link_libraries(safe_path_test PRIVATE mtp_explorer_core)
    add_test(NAME safe_path_test COMMAND safe_path_test)

    add_executable(posix_rooted_fs_test tests/posix_rooted_fs_test.cpp)
    target_link_libraries(posix_rooted_fs_test PRIVATE mtp_explorer_core)
    add_test(NAME posix_rooted_fs_test COMMAND posix_rooted_fs_test)

    add_executable(posix_filesystem_provider_test tests/posix_filesystem_provider_test.cpp)
    target_link_libraries(posix_filesystem_provider_test PRIVATE mtp_explorer_core)
    add_test(NAME posix_filesystem_provider_test COMMAND posix_filesystem_provider_test)

    add_executable(composite_filesystem_provider_test tests/composite_filesystem_provider_test.cpp)
    target_link_libraries(composite_filesystem_provider_test PRIVATE mtp_explorer_core)
    add_test(NAME composite_filesystem_provider_test COMMAND composite_filesystem_provider_test)

    add_executable(controller_browser_test tests/controller_browser_test.cpp)
    target_link_libraries(controller_browser_test PRIVATE mtp_explorer_core)
    add_test(NAME controller_browser_test COMMAND controller_browser_test)

    add_executable(mtp_container_test tests/mtp_container_test.cpp)
    target_link_libraries(mtp_container_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_container_test COMMAND mtp_container_test)

    add_executable(mtp_command_test tests/mtp_command_test.cpp)
    target_link_libraries(mtp_command_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_command_test COMMAND mtp_command_test)

    add_executable(mtp_response_test tests/mtp_response_test.cpp)
    target_link_libraries(mtp_response_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_response_test COMMAND mtp_response_test)

    add_executable(mtp_dataset_reader_test tests/mtp_dataset_reader_test.cpp)
    target_link_libraries(mtp_dataset_reader_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_dataset_reader_test COMMAND mtp_dataset_reader_test)

    add_executable(mtp_session_test tests/mtp_session_test.cpp)
    target_link_libraries(mtp_session_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_session_test COMMAND mtp_session_test)

    add_executable(mtp_transport_io_test tests/mtp_transport_io_test.cpp)
    target_link_libraries(mtp_transport_io_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_transport_io_test COMMAND mtp_transport_io_test)

    add_executable(mtp_wire_session_test tests/mtp_wire_session_test.cpp)
    target_link_libraries(mtp_wire_session_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_wire_session_test COMMAND mtp_wire_session_test)

    add_executable(mtp_wire_browse_test tests/mtp_wire_browse_test.cpp)
    target_link_libraries(mtp_wire_browse_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_wire_browse_test COMMAND mtp_wire_browse_test)

    add_executable(mtp_wire_browser_test tests/mtp_wire_browser_test.cpp)
    target_link_libraries(mtp_wire_browser_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_wire_browser_test COMMAND mtp_wire_browser_test)

    add_executable(mtp_wire_file_system_provider_test tests/mtp_wire_file_system_provider_test.cpp)
    target_link_libraries(mtp_wire_file_system_provider_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_wire_file_system_provider_test COMMAND mtp_wire_file_system_provider_test)

    # Stateful protocol peer for end-to-end MTP session, storage, browsing, and download tests.
    add_executable(mtp_device_simulator_test tests/mtp_device_simulator_test.cpp)
    target_link_libraries(mtp_device_simulator_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_device_simulator_test COMMAND mtp_device_simulator_test)

    add_executable(pending_upload_journal_test tests/pending_upload_journal_test.cpp)
    target_link_libraries(pending_upload_journal_test PRIVATE mtp_explorer_core)
    add_test(NAME pending_upload_journal_test COMMAND pending_upload_journal_test)

    # Linker-wrapped POSIX calls provide deterministic persistence fault
    # injection without changing production journal APIs or code paths.
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND UNIX)
        add_executable(pending_upload_journal_fault_test
            tests/pending_upload_journal_fault_test.cpp)
        target_link_libraries(pending_upload_journal_fault_test PRIVATE mtp_explorer_core)
        target_link_options(pending_upload_journal_fault_test PRIVATE
            -Wl,--wrap=fsync
            -Wl,--wrap=write
            -Wl,--wrap=renameat
            -Wl,--wrap=close
        )
        add_test(NAME pending_upload_journal_fault_test
                 COMMAND pending_upload_journal_fault_test)
    endif()

    add_executable(mtp_usb_fs_transport_test tests/mtp_usb_fs_transport_test.cpp)
    target_link_libraries(mtp_usb_fs_transport_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_usb_fs_transport_test COMMAND mtp_usb_fs_transport_test)

    add_executable(mtp_usb_descriptor_test tests/mtp_usb_descriptor_test.cpp)
    target_link_libraries(mtp_usb_descriptor_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_usb_descriptor_test COMMAND mtp_usb_descriptor_test)

    add_executable(mtp_transport_contract_test tests/mtp_transport_contract_test.cpp)
    target_link_libraries(mtp_transport_contract_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_transport_contract_test COMMAND mtp_transport_contract_test)

    add_executable(mtp_device_info_test tests/mtp_device_info_test.cpp)
    target_link_libraries(mtp_device_info_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_device_info_test COMMAND mtp_device_info_test)

    add_executable(mtp_storage_info_test tests/mtp_storage_info_test.cpp)
    target_link_libraries(mtp_storage_info_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_storage_info_test COMMAND mtp_storage_info_test)

    add_executable(mtp_object_info_test tests/mtp_object_info_test.cpp)
    target_link_libraries(mtp_object_info_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_object_info_test COMMAND mtp_object_info_test)

    add_executable(mtp_object_info_upload_test tests/mtp_object_info_upload_test.cpp)
    target_link_libraries(mtp_object_info_upload_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_object_info_upload_test COMMAND mtp_object_info_upload_test)
endif()
