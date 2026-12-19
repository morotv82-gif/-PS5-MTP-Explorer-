cmake_minimum_required(VERSION 3.16)
project(ps5_mtp_explorer_core VERSION 0.1.0 LANGUAGES C CXX)

option(MTP_EXPLORER_BUILD_TESTS "Build platform-independent tests" ON)
option(MTP_EXPLORER_BUILD_PS5_POSIX_PROBE "Build the PS5 SDK POSIX API compile/link probe (requires the PS5 toolchain)" OFF)
option(MTP_EXPLORER_BUILD_PS5_PAYLOAD "Build the diagnostic PS5 ELF payload (requires the PS5 toolchain)" OFF)
option(MTP_EXPLORER_BUILD_PS5_LIBUSB20 "Build the vendored FreeBSD 11.4 libusb20 UGEN backend (requires the PS5 SDK)" OFF)

# Host suite covers provider-neutral file operations, conflict planning, and streaming copy integration.

add_library(mtp_explorer_core
    src/core/transfer_job.cpp
    src/core/transfer_queue.cpp
    src/core/transfer_rate_meter.cpp
    src/core/transfer_queue_view.cpp
    src/core/transfer_coordinator.cpp
    src/core/file_transfer.cpp
    src/core/file_operations.cpp
    src/core/file_copy_service.cpp
    src/core/mtp_file_transfer.cpp
    src/core/file_browser_model.cpp
    src/core/storage_roots.cpp
    src/core/controller_browser.cpp
    src/core/safe_path.cpp
    src/core/posix_rooted_fs.cpp
    src/core/posix_filesystem_provider.cpp
    src/core/mtp_container.cpp
    src/core/mtp_session.cpp
    src/core/mtp_device_info.cpp
    src/core/mtp_storage_info.cpp
    src/core/mtp_object_info.cpp
    src/core/mtp_object_info_upload.cpp
    src/core/mtp_usb_descriptor.cpp
)
target_include_directories(mtp_explorer_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_features(mtp_explorer_core PUBLIC cxx_std_17)

if(MTP_EXPLORER_BUILD_PS5_POSIX_PROBE)
    add_executable(ps5_sdk_posix_probe tests/ps5_sdk_posix_probe.cpp)
    add_executable(ps5_sdk_usb_ioctl_probe tests/ps5_sdk_usb_ioctl_probe.cpp)
endif()

if(MTP_EXPLORER_BUILD_PS5_LIBUSB20)
    # FreeBSD 11.4 libusb20 implementation; SDK headers are from the same ABI era.
    # This only builds the userland backend. Device nodes/ioctl availability on PS5
    # remain runtime questions and are not implied by successful compilation.
    add_library(ps5_libusb20 STATIC
        third_party/freebsd_libusb20/libusb20.c
        third_party/freebsd_libusb20/libusb20_desc.c
        third_party/freebsd_libusb20/libusb20_ugen20.c
    )
    target_include_directories(ps5_libusb20 PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freebsd_libusb20
    )
    set_target_properties(ps5_libusb20 PROPERTIES
        C_STANDARD 99
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS ON
        POSITION_INDEPENDENT_CODE ON
    )

    add_library(ps5_ugen_mtp_transport STATIC
        src/ps5/ugen_mtp_transport.cpp
    )
    target_include_directories(ps5_ugen_mtp_transport PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(ps5_ugen_mtp_transport PUBLIC ps5_libusb20)
    target_compile_features(ps5_ugen_mtp_transport PUBLIC cxx_std_17)
endif()

if(MTP_EXPLORER_BUILD_PS5_PAYLOAD)
    if(NOT MTP_EXPLORER_BUILD_PS5_LIBUSB20)
        message(FATAL_ERROR "The diagnostic PS5 payload requires MTP_EXPLORER_BUILD_PS5_LIBUSB20=ON")
    endif()
    add_executable(ps5_mtp_explorer_payload src/ps5/payload_main.cpp)
    target_link_libraries(ps5_mtp_explorer_payload PRIVATE
        mtp_explorer_core
        ps5_libusb20
        ps5_ugen_mtp_transport
    )
    target_compile_features(ps5_mtp_explorer_payload PRIVATE cxx_std_17)
    set_target_properties(ps5_mtp_explorer_payload PROPERTIES
        OUTPUT_NAME "ps5_mtp_explorer"
        SUFFIX ".elf"
    )
endif()

if(MTP_EXPLORER_BUILD_TESTS)
    enable_testing()

    add_executable(transfer_job_test tests/transfer_job_test.cpp)
    target_link_libraries(transfer_job_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_job_test COMMAND transfer_job_test)

    add_executable(transfer_queue_test tests/transfer_queue_test.cpp)
    target_link_libraries(transfer_queue_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_queue_test COMMAND transfer_queue_test)

    add_executable(transfer_rate_meter_test tests/transfer_rate_meter_test.cpp)
    target_link_libraries(transfer_rate_meter_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_rate_meter_test COMMAND transfer_rate_meter_test)

    add_executable(transfer_queue_view_test tests/transfer_queue_view_test.cpp)
    target_link_libraries(transfer_queue_view_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_queue_view_test COMMAND transfer_queue_view_test)

    add_executable(transfer_coordinator_test tests/transfer_coordinator_test.cpp)
    target_link_libraries(transfer_coordinator_test PRIVATE mtp_explorer_core)
    add_test(NAME transfer_coordinator_test COMMAND transfer_coordinator_test)

    add_executable(file_transfer_test tests/file_transfer_test.cpp)
    target_link_libraries(file_transfer_test PRIVATE mtp_explorer_core)
    add_test(NAME file_transfer_test COMMAND file_transfer_test)

    add_executable(file_operations_test tests/file_operations_test.cpp)
    target_link_libraries(file_operations_test PRIVATE mtp_explorer_core)
    add_test(NAME file_operations_test COMMAND file_operations_test)

    add_executable(file_copy_service_test tests/file_copy_service_test.cpp)
    target_link_libraries(file_copy_service_test PRIVATE mtp_explorer_core)
    add_test(NAME file_copy_service_test COMMAND file_copy_service_test)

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

    add_executable(controller_browser_test tests/controller_browser_test.cpp)
    target_link_libraries(controller_browser_test PRIVATE mtp_explorer_core)
    add_test(NAME controller_browser_test COMMAND controller_browser_test)

    add_executable(mtp_container_test tests/mtp_container_test.cpp)
    target_link_libraries(mtp_container_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_container_test COMMAND mtp_container_test)

    add_executable(mtp_session_test tests/mtp_session_test.cpp)
    target_link_libraries(mtp_session_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_session_test COMMAND mtp_session_test)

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

    add_executable(mtp_usb_descriptor_test tests/mtp_usb_descriptor_test.cpp)
    target_link_libraries(mtp_usb_descriptor_test PRIVATE mtp_explorer_core)
    add_test(NAME mtp_usb_descriptor_test COMMAND mtp_usb_descriptor_test)
endif()
