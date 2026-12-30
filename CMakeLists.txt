cmake_minimum_required(VERSION 3.22)
project(zalos VERSION 1.8.2 LANGUAGES C CXX)
option(BUILD_TESTING "Build unit tests" ON)
option(ZALOS_USE_MIMALLOC "Embed static mimalloc allocator in zalos" ON)
if(ANDROID)
    # mimalloc's static override clashes with bionic/libc++ on Android:
    # std::string temporaries crash in operator delete.
    set(ZALOS_USE_MIMALLOC OFF)
endif()
set(ZALOS_SANITIZE "" CACHE STRING "Sanitizers for every target (for example address;undefined or thread)")
option(ZALOS_COVERAGE "Instrument every target for gcov coverage" OFF)
option(ZALOS_UNITY_BUILD "Batch core and app sources into unity translation units" ON)
set(ZALOS_UNITY_BATCH_SIZE 8 CACHE STRING "Sources per unity translation unit")
option(ZALOS_SPLIT_DWARF "Split debug info into .dwo files in Debug test builds" ON)
set(ZALOS_PGO_MODE "OFF" CACHE STRING "Profile-Guided Optimization mode: OFF, GENERATE, or USE")
set(ZALOS_PGO_DIR "${CMAKE_BINARY_DIR}/pgo-data" CACHE PATH "Directory for PGO profile data")
if(ZALOS_SANITIZE)
    string(REPLACE ";" "," ZALOS_SANITIZE_FLAG "${ZALOS_SANITIZE}")
    add_compile_options(-fsanitize=${ZALOS_SANITIZE_FLAG} -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=${ZALOS_SANITIZE_FLAG})
elseif(ZALOS_PGO_MODE STREQUAL "GENERATE")
    add_compile_options(-fprofile-generate=${ZALOS_PGO_DIR})
    add_link_options(-fprofile-generate=${ZALOS_PGO_DIR})
elseif(ZALOS_PGO_MODE STREQUAL "USE")
    add_compile_options(-fprofile-use=${ZALOS_PGO_DIR} -fprofile-correction)
    add_link_options(-fprofile-use=${ZALOS_PGO_DIR} -fprofile-correction -Wl,-z,keep-text-section-prefix)
endif()
if(ZALOS_COVERAGE)
    add_compile_options(--coverage -O0 -g)
    add_link_options(--coverage)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-ffunction-sections -fdata-sections -fstack-protector-strong)
    if(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
        add_compile_options(-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2)
    endif()
    add_link_options(-Wl,--gc-sections)
    find_program(ZALOS_MOLD_LINKER mold)
    if(ZALOS_MOLD_LINKER)
        include(CheckLinkerFlag)
        check_linker_flag(CXX "-fuse-ld=mold" zalos_mold_ok)
        if(zalos_mold_ok)
            add_link_options(-fuse-ld=mold)
            if(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
                add_link_options(-Wl,--icf=all)
            endif()
        endif()
    endif()
    if(BUILD_TESTING AND CMAKE_BUILD_TYPE STREQUAL "Debug")
        if(ZALOS_SPLIT_DWARF AND NOT ZALOS_SANITIZE AND NOT ZALOS_COVERAGE)
            include(CheckCXXCompilerFlag)
            check_cxx_compiler_flag("-gsplit-dwarf" zalos_split_dwarf_ok)
            if(zalos_split_dwarf_ok)
                add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-gsplit-dwarf>)
            endif()
        endif()
        foreach(lang C CXX)
            set(CMAKE_${lang}_ARCHIVE_CREATE "<CMAKE_AR> qc --thin <TARGET> <LINK_FLAGS> <OBJECTS>")
            set(CMAKE_${lang}_ARCHIVE_APPEND "<CMAKE_AR> q --thin <TARGET> <LINK_FLAGS> <OBJECTS>")
        endforeach()
    endif()
endif()

if(NOT "$ENV{ZALOS_EMULATED}" STREQUAL "1"
   AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$"
   AND CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
    include(CheckIPOSupported)
    check_ipo_supported(RESULT zalos_ipo_ok)
    if(zalos_ipo_ok)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    endif()
endif()

if(ANDROID)
    add_compile_definitions(ZALOS_PLATFORM_ANDROID)
    # Qt's AUTOUIC tries to read headers like platform/ui_state.h as .ui files.
    set(CMAKE_AUTOUIC OFF)
endif()

set(ZALOS_PLATFORM_BACKEND "auto" CACHE STRING "Platform backend: auto, linux, stub")
if(ZALOS_PLATFORM_BACKEND STREQUAL "auto")
    if(ANDROID)
        set(ZALOS_PLATFORM_BACKEND "stub")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(ZALOS_PLATFORM_BACKEND "linux")
    else()
        set(ZALOS_PLATFORM_BACKEND "stub")
    endif()
endif()
if(NOT ZALOS_PLATFORM_BACKEND STREQUAL "linux" AND NOT ZALOS_PLATFORM_BACKEND STREQUAL "stub")
    message(FATAL_ERROR "Invalid ZALOS_PLATFORM_BACKEND='${ZALOS_PLATFORM_BACKEND}' (expected auto, linux, or stub)")
endif()
message(STATUS "Platform backend: ${ZALOS_PLATFORM_BACKEND}")

set(ZALOS_QT_COMPONENTS Core Gui Qml Quick Network Svg)
if(ZALOS_PLATFORM_BACKEND STREQUAL "linux")
    list(APPEND ZALOS_QT_COMPONENTS DBus)
endif()
if(ANDROID)
    list(APPEND ZALOS_QT_COMPONENTS Widgets)
endif()
find_package(Qt6 6.8 REQUIRED COMPONENTS ${ZALOS_QT_COMPONENTS})
qt_standard_project_setup()

find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(LZMA QUIET liblzma)
    pkg_check_modules(ZSTD QUIET IMPORTED_TARGET libzstd)
endif()
if(NOT LZMA_FOUND)
    find_package(LibLZMA REQUIRED)
    set(LZMA_INCLUDE_DIRS ${LIBLZMA_INCLUDE_DIRS})
    set(LZMA_LIBRARIES ${LIBLZMA_LIBRARIES})
endif()
if(NOT ZSTD_FOUND)
    find_package(zstd CONFIG REQUIRED)
    if(TARGET zstd::libzstd_shared)
        add_library(PkgConfig::ZSTD ALIAS zstd::libzstd_shared)
    elseif(TARGET zstd::libzstd_static)
        add_library(PkgConfig::ZSTD ALIAS zstd::libzstd_static)
    else()
        message(FATAL_ERROR "zstd target not found")
    endif()
endif()

if(DEFINED ENV{ZALOS_FFMPEG_INCLUDE_DIR} AND EXISTS "$ENV{ZALOS_FFMPEG_INCLUDE_DIR}/libavcodec/avcodec.h")
    set(ZALOS_FFMPEG_INCLUDE_DIRS "$ENV{ZALOS_FFMPEG_INCLUDE_DIR}")
elseif(EXISTS "/opt/ffmpeg/include/libavcodec/avcodec.h")
    set(ZALOS_FFMPEG_INCLUDE_DIRS "/opt/ffmpeg/include")
else()
    if(PkgConfig_FOUND)
        pkg_check_modules(ZALOS_FFMPEG
            libavcodec>=60.31
            libavformat>=60.16
            libavutil>=58.29
            libswresample>=4.12
            libswscale>=7.5)
    endif()
    if(NOT ZALOS_FFMPEG_FOUND)
        message(FATAL_ERROR "FFmpeg 6.1 or newer development files not found "
            "(libavcodec, libavformat, libavutil, libswresample, libswscale). "
            "Install them or set the ZALOS_FFMPEG_INCLUDE_DIR environment variable to their include directory.")
    endif()
endif()

include(CheckIncludeFileCXX)
if(ANDROID)
    set(ZALOS_ANDROID_PREFIX "/opt/zalos-android-sysroot" CACHE PATH "Prefix of the prebuilt Android dependency sysroot")
    set(CMAKE_REQUIRED_INCLUDES "${ZALOS_ANDROID_PREFIX}/include")
    include_directories(SYSTEM "${ZALOS_ANDROID_PREFIX}/include")
    link_directories("${ZALOS_ANDROID_PREFIX}/lib")
endif()
check_include_file_cxx(wels/codec_api.h ZALOS_HAVE_OPENH264)
if(ZALOS_HAVE_OPENH264)
    add_compile_definitions(ZALOS_HAVE_OPENH264)
else()
    message(WARNING "OpenH264 headers (wels/codec_api.h) not found: call video will be unavailable")
endif()

include(GNUInstallDirs)

set(ZALOS_COMMON_SOURCES
    src/core/crypto/db_cross.h
    src/core/crypto/db_cross.cpp
    src/core/db/sqlite_db.h
    src/core/db/sqlite_db.cpp
    src/core/network/realtime_socket.h
    src/core/network/realtime_socket.cpp
    src/core/network/ws_frame_codec.h
    src/core/network/ws_frame_codec.cpp
    src/core/network/ws_handshake.h
    src/core/network/ws_handshake.cpp
    src/core/fs/file_utils.h
    src/core/fs/file_utils.cpp
    src/core/media/media_utils.h
    src/core/media/media_utils.cpp
    src/core/call/platform_camera.h
    src/core/call/camera_sender.h
    src/core/call/camera_sender.cpp
    src/core/call/screen_grabber.h
    src/core/call/screen_grabber.cpp
    src/core/call/h264_codec.h
    src/core/call/h264_codec.cpp
    src/core/call/peer_video.h
    src/core/call/peer_video.cpp
    src/core/call/portal_screen_cast.h
    src/core/call/pipewire_video_stream.h
    src/core/platform/single_instance.h
    src/core/platform/single_instance.cpp
    src/core/base/dynlib.h
    src/core/base/image_paint.h
    src/core/base/dynlib.cpp
    src/core/base/memory_tuning.h
    src/core/base/memory_tuning.cpp
    src/core/base/zstd_util.h
    src/core/base/zstd_util.cpp
    src/core/base/image_failures.h
    src/core/base/image_failures.cpp
    src/core/base/notice_localizer.h
    src/core/network/message_scheduler.h
    src/core/network/message_scheduler.cpp
    src/core/media/z_video_frame.h
    src/core/media/z_video_frame.cpp
    src/core/media/video_frame_image.h
    src/core/media/video_frame_image.cpp
    src/core/media/ffmpeg_lazy.h
    src/core/media/ffmpeg_lazy.cpp
    src/core/media/miniaudio_engine.h
    src/core/media/miniaudio_engine.cpp
    src/core/media/z_media_player.h
    src/core/media/z_media_player.cpp
    src/core/media/voice_recorder.h
    src/core/media/voice_recorder.cpp
    src/core/media/voice_playback.h
    src/core/media/voice_playback.cpp
    src/core/platform/font_choice.h
    src/core/platform/shortcut_map.h
    src/core/platform/shortcut_map.cpp
    src/core/platform/wheel_boost.h
    src/core/platform/wheel_boost.cpp
    src/core/platform/swipe_back.h
    src/core/platform/swipe_back.cpp
    src/core/platform/wheel_zoom.h
    src/core/platform/wheel_zoom.cpp
    src/core/platform/middle_autoscroll.h
    src/core/platform/middle_autoscroll.cpp
    src/core/platform/leftover_mounts.h
    src/core/platform/platform_capabilities.h
    src/core/platform/platform_capabilities.cpp
    src/core/platform/secret_store.h
    src/core/platform/file_reveal.h
    src/core/platform/system_power_monitor.h
    src/core/platform/os_runtime.h
    src/core/platform/idle_trim.h
    src/core/platform/input_activity.h
    src/core/platform/idle_trim.cpp
    src/core/platform/input_activity.cpp
    src/core/platform/input_method_control.h
    src/core/platform/input_method_control.cpp
    src/core/platform/app_lock.h
    src/core/platform/app_lock.cpp
    src/core/platform/portal_request.h
    src/core/platform/background_portal.h
    src/core/platform/background_portal.cpp
    src/core/platform/print_portal.h
    src/core/platform/print_portal.cpp
    src/core/platform/media_controls.h
    src/core/platform/media_controls.cpp
    src/core/platform/storage_manager.h
    src/core/platform/storage_manager.cpp
    src/core/base/app_settings.h
    src/core/base/app_settings.cpp
    src/core/platform/window_frame.h
    src/core/platform/window_frame.cpp
    src/core/network/error_catalog.h
    src/core/network/error_catalog.cpp
    src/core/base/url_policy.h
    src/core/base/url_policy.cpp
    src/core/base/repeat_gate.h
    src/core/base/wheel_steps.h
    src/core/network/guarded_network_access_manager.h
    src/core/network/guarded_network_access_manager.cpp
    src/core/network/safe_network_access_manager.h
    src/core/network/safe_network_access_manager.cpp
    src/core/network/curl_reply.h
    src/core/network/curl_reply.cpp
    src/core/network/curl_runtime.h
    src/core/network/curl_runtime.cpp
    src/core/network/proxy_resolver.h
    src/core/network/proxy_resolver.cpp
    src/core/base/epoch_time.h
    src/core/base/timeouts.h
    src/core/network/vietqr.h
    src/core/network/vietqr.cpp
    src/core/network/bank_catalog.h
    src/core/network/bank_catalog.cpp
    src/core/network/bank_directory.h
    src/core/network/bank_directory.cpp
    src/core/network/message_translator.h
    src/core/network/message_translator.cpp
    src/core/base/bounded_hash.h
    src/core/network/deep_link.h
    src/core/network/deep_link.cpp
    src/core/models/message_search_model.h
    src/core/models/message_search_model.cpp
    src/core/models/shared_item.h
    src/core/models/cloud_items_model.h
    src/core/models/cloud_items_model.cpp
    src/core/models/variant_row_model.h
    src/core/models/variant_row_model.cpp
    src/core/models/row_list_model.h
    src/core/models/row_list_model.cpp
    src/core/models/selection_set.h
    src/core/models/selection_set.cpp
    src/core/models/conversation_shared_model.h
    src/core/models/conversation_shared_model.cpp
    src/core/models/emoji_catalog.h
    src/core/models/emoji_catalog_data.h
    src/core/models/emoji_catalog.cpp
    src/core/models/mention_tracker.h
    src/core/models/mention_tracker.cpp
    src/core/models/rich_composer.h
    src/core/models/rich_composer.cpp
    src/core/models/message_splitter.h
    src/core/models/message_splitter.cpp
    src/core/sync/v2/sync_v2_crypto.cpp
    src/core/sync/v2/sync_v2_frames.cpp
    src/core/network/zalo_crypto.h
    src/core/network/zalo_crypto.cpp
    src/core/base/user_agent.h
    src/core/base/user_agent.cpp
    src/core/network/qr_encoder.h
    src/core/network/qr_encoder.cpp
    src/core/models/list_diff.h
    src/core/models/conversation_model.h
    src/core/models/conversation_model.cpp
    src/core/models/message_merge.h
    src/core/models/message_merge.cpp
    src/core/models/message_model.h
    src/core/models/message_model.cpp
    src/core/models/message_model_format.cpp
    src/core/models/message_model_runs.cpp
    src/core/models/message_model_merge.cpp
    src/core/models/message_model_store.cpp
    src/core/models/message_model_internal.h
    src/core/models/contact_model.h
    src/core/models/contact_model.cpp
    src/core/models/poll_view.cpp
    src/core/views/business_views.h
    src/core/views/business_views.cpp
    src/core/views/settings_views.h
    src/core/views/settings_views.cpp
    src/core/views/social_views.h
    src/core/views/social_views.cpp
    src/core/views/media_views.h
    src/core/views/media_views.cpp
    src/core/views/message_extra_views.h
    src/core/views/map_reader.h
    src/core/views/map_views.h
    src/core/views/message_extra_views.cpp
    src/core/views/chat_pin_views.h
    src/core/views/chat_pin_views.cpp
    src/core/views/chat_reaction_views.h
    src/core/views/chat_reaction_views.cpp
    src/core/views/chat_suggest_views.h
    src/core/views/chat_suggest_views.cpp
    src/core/views/file_state_views.h
    src/core/views/file_state_views.cpp
    src/core/views/chat_composer_views.h
    src/core/views/chat_composer_views.cpp
    src/core/views/chat_scroll_views.h
    src/core/views/chat_scroll_views.cpp
    src/core/platform/browser_session_reader.h
    src/core/platform/browser_session_reader.cpp
    src/core/platform/system_tray.h
    src/core/platform/system_tray.cpp
    src/core/platform/system_tray_icon.h
    src/core/platform/system_tray_icon.cpp
    src/core/platform/sound_engine.h
    src/core/platform/sound_engine.cpp
    src/core/platform/render_profile.cpp
    src/core/platform/vulkan_probe.h
    src/core/platform/vulkan_probe.cpp
    src/core/platform/multimedia_support.cpp
    src/core/platform/app_updater.cpp
    src/core/platform/desktop_entry.cpp
    src/core/platform/desktop_entry.h
    src/core/platform/avatar_image_provider.h
    src/core/platform/avatar_image_provider.cpp
    src/core/platform/avatar_image_ops.h
    src/core/platform/avatar_image_ops.cpp
    src/core/platform/notification_icon.h
    src/core/platform/notification_icon.cpp
    src/core/offline/pc_backup.h
    src/core/offline/pc_backup.cpp
)

if(ZALOS_PLATFORM_BACKEND STREQUAL "linux")
    list(APPEND ZALOS_COMMON_SOURCES
        src/core/call/linux/v4l2_camera_linux.cpp
        src/core/call/linux/portal_screen_cast_linux.cpp
        src/core/call/linux/pipewire_video_stream_linux.cpp
        src/core/platform/linux/secret_store_linux.cpp
        src/core/platform/linux/file_reveal_linux.cpp
        src/core/platform/linux/system_power_monitor_linux.cpp
        src/core/platform/linux/system_tray_dbus.h
        src/core/platform/linux/system_tray_dbus.cpp
        src/core/platform/linux/system_tray_linux.cpp
        src/core/platform/linux/media_controls_dbus.h
        src/core/platform/linux/media_controls_linux.cpp
        src/core/platform/linux/print_portal_linux.cpp
        src/core/platform/linux/portal_request_linux.cpp
        src/core/platform/linux/theme_system_linux.cpp
        src/core/platform/linux/background_portal_linux.cpp
        src/core/platform/linux/browser_session_reader_linux.cpp
        src/core/platform/linux/vulkan_probe_linux.cpp
        src/core/platform/linux/dependency_report_linux.cpp
        src/core/platform/linux/leftover_mounts_linux.cpp
        src/core/platform/linux/os_runtime_linux.cpp
    )
else()
    list(APPEND ZALOS_COMMON_SOURCES
        src/core/call/stub/camera_stub.cpp
        src/core/call/stub/portal_screen_cast_stub.cpp
        src/core/platform/stub/secret_store_stub.cpp
        src/core/platform/stub/file_reveal_stub.cpp
        src/core/platform/stub/system_power_monitor_stub.cpp
        src/core/platform/stub/system_tray_stub.cpp
        src/core/platform/stub/media_controls_stub.cpp
        src/core/platform/stub/print_portal_stub.cpp
        src/core/platform/stub/portal_request_stub.cpp
        src/core/platform/stub/theme_system_stub.cpp
        src/core/platform/stub/background_portal_stub.cpp
        src/core/platform/stub/browser_session_reader_stub.cpp
        src/core/platform/stub/vulkan_probe_stub.cpp
        src/core/platform/stub/dependency_report_stub.cpp
        src/core/platform/stub/leftover_mounts_stub.cpp
        src/core/platform/stub/os_runtime_stub.cpp
    )
endif()

if(ANDROID)
    list(APPEND ZALOS_COMMON_SOURCES
        src/core/platform/android/android_bridge.h
        src/core/platform/android/android_bridge.cpp
        src/core/platform/android/android_platform.h
        src/core/platform/android/android_platform.cpp
    )
endif()

option(ZALOS_SYSTEM_YYJSON "Link against the system yyjson (0.8.0 or newer) instead of the bundled 0.13.0" OFF)
if(ZALOS_SYSTEM_YYJSON)
    pkg_check_modules(ZALOS_YYJSON QUIET IMPORTED_TARGET yyjson>=0.8.0)
    if(ZALOS_YYJSON_FOUND)
        set(ZALOS_YYJSON_TARGET PkgConfig::ZALOS_YYJSON)
        message(STATUS "yyjson: system ${ZALOS_YYJSON_VERSION} (pkg-config)")
    else()
        find_package(yyjson CONFIG REQUIRED)
        set(ZALOS_YYJSON_TARGET yyjson::yyjson)
        message(STATUS "yyjson: system (CMake package, version not checked)")
    endif()
    add_library(zalos_core_common STATIC ${ZALOS_COMMON_SOURCES})
    set(ZALOS_YYJSON_INCLUDE_DIR)
else()
    add_library(zalos_yyjson OBJECT third_party/yyjson/yyjson.c)
    set_target_properties(zalos_yyjson PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        INTERPROCEDURAL_OPTIMIZATION OFF
    )
    target_include_directories(zalos_yyjson PRIVATE third_party/yyjson)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(zalos_yyjson PRIVATE -O2 -Wno-unused-function -Wno-unused-parameter)
    endif()
    add_library(zalos_core_common STATIC ${ZALOS_COMMON_SOURCES} $<TARGET_OBJECTS:zalos_yyjson>)
    set(ZALOS_YYJSON_TARGET)
    set(ZALOS_YYJSON_INCLUDE_DIR third_party/yyjson)
endif()
if(ANDROID)
    # Qt's AUTOUIC tries to read headers like platform/ui_state.h as .ui files.
    set_target_properties(zalos_core_common PROPERTIES AUTOUIC OFF)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(zalos_core_common PRIVATE $<$<CONFIG:Release>:-Os>)
endif()
option(ZALOS_SYSTEM_SQLITE "Link against the system SQLite (3.45.0 or newer, built with FTS5) instead of the bundled 3.55.0" OFF)
if(ZALOS_SYSTEM_SQLITE)
    pkg_check_modules(ZALOS_SQLITE3 REQUIRED IMPORTED_TARGET sqlite3>=3.45.0)
    target_link_libraries(zalos_core_common PUBLIC PkgConfig::ZALOS_SQLITE3)
    set(ZALOS_SQLITE_INCLUDE_DIR)
    message(STATUS "SQLite: system ${ZALOS_SQLITE3_VERSION} (pkg-config)")
else()
    add_library(zalos_sqlite OBJECT third_party/sqlite/sqlite3.c)
    set_target_properties(zalos_sqlite PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        INTERPROCEDURAL_OPTIMIZATION OFF
    )
    target_compile_definitions(zalos_sqlite PRIVATE
        SQLITE_THREADSAFE=2
        SQLITE_ENABLE_FTS5
        SQLITE_OMIT_LOAD_EXTENSION
        SQLITE_OMIT_SHARED_CACHE
        SQLITE_OMIT_DEPRECATED
        SQLITE_OMIT_COMPLETE
        SQLITE_DEFAULT_MEMSTATUS=0
        SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
        SQLITE_DEFAULT_FOREIGN_KEYS=0
        SQLITE_LIKE_DOESNT_MATCH_BLOBS
        SQLITE_MAX_EXPR_DEPTH=0
        SQLITE_USE_URI=0)
    target_compile_options(zalos_sqlite PRIVATE -O2 -fvisibility=hidden -ffunction-sections -fdata-sections -Wno-unused-parameter)
    target_sources(zalos_core_common PRIVATE $<TARGET_OBJECTS:zalos_sqlite>)
    target_include_directories(zalos_core_common PRIVATE third_party/sqlite)
    set(ZALOS_SQLITE_INCLUDE_DIR third_party/sqlite)
    message(STATUS "SQLite: bundled 3.55.0")
endif()
target_include_directories(zalos_core_common PUBLIC
    src/core/models src/core/call src/core/offline src/core/network src/core/platform src/core/media
    src
    src/core
    ${ZALOS_YYJSON_INCLUDE_DIR}
    third_party
    third_party/unordered_dense
    ${LZMA_INCLUDE_DIRS}
    ${ZALOS_FFMPEG_INCLUDE_DIRS}
)
target_include_directories(zalos_core_common PRIVATE third_party/mimalloc/include)
target_compile_definitions(zalos_core_common PRIVATE ZALOS_APP_VERSION="${PROJECT_VERSION}")
target_precompile_headers(zalos_core_common PRIVATE src/core/pch.h)
if(ZALOS_UNITY_BUILD AND NOT ZALOS_COVERAGE)
    set_target_properties(zalos_core_common PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE ${ZALOS_UNITY_BATCH_SIZE})
    set_source_files_properties(src/core/media/miniaudio_engine.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
endif()
qt_extract_metatypes(zalos_core_common)
target_link_libraries(zalos_core_common PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::Network
    Qt6::Svg
    OpenSSL::Crypto
    ZLIB::ZLIB
    ${LZMA_LIBRARIES}
    PkgConfig::ZSTD
    ${ZALOS_YYJSON_TARGET}
    ${CMAKE_DL_LIBS}
)
if(ZALOS_PLATFORM_BACKEND STREQUAL "linux")
    target_compile_definitions(zalos_core_common PUBLIC ZALOS_PLATFORM_LINUX)
    target_link_libraries(zalos_core_common PUBLIC Qt6::DBus)
endif()

set(ZALOS_APP_SOURCES
    src/core/call/call_bridge.h
    src/core/call/call_bridge.cpp
    src/core/call/call_engine_process.h
    src/core/call/call_engine_process.cpp
    src/core/call/call_capture.h
    src/core/call/call_capture.cpp
    src/core/call/call_devices.h
    src/core/call/call_devices.cpp
    src/core/call/call_stage_item.h
    src/core/call/call_stage_item.cpp
    src/core/call/call_texts.h
    src/core/call/call_texts.cpp
    src/core/call/call_video_feed.h
    src/core/call/call_video_feed.cpp
    src/core/call/call_wire.h
    src/core/call/call_wire.cpp
    src/core/call/group_call_tiles.h
    src/core/call/group_call_tiles.cpp
    src/core/call/call_views.h
    src/core/call/call_views.cpp
    src/core/platform/desktop_notifications.h
    src/core/platform/desktop_notifications.cpp
    src/core/media/media_qml_types.h
    src/core/media/software_video_item.h
    src/core/media/software_video_item.cpp
    src/core/network/service_hooks.h
    src/core/network/group_admin.h
    src/core/network/group_admin.cpp
    src/core/network/quick_messages.h
    src/core/network/quick_messages.cpp
    src/core/network/voice_transcriber.h
    src/core/network/voice_transcriber.cpp
    src/core/network/label_manager.h
    src/core/network/label_manager.cpp
    src/core/network/business_tools.h
    src/core/network/business_tools.cpp
    src/core/platform/ui_state.h
    src/core/platform/ui_state.cpp
    src/core/platform/screenshot_service.h
    src/core/platform/screenshot_service.cpp
    src/core/platform/screenshot_annotations.h
    src/core/platform/screenshot_annotations.cpp
    src/core/network/sticker_store.h
    src/core/network/sticker_store.cpp
    src/core/network/session_service.h
    src/core/network/app_preferences.h
    src/core/network/app_preferences.cpp
    src/core/platform/render_settings.h
    src/core/platform/render_settings.cpp
    src/core/platform/sound_preview.h
    src/core/platform/sound_preview.cpp
    src/core/platform/autostart.h
    src/core/platform/autostart.cpp
    src/core/network/bank_accounts.h
    src/core/network/bank_accounts.cpp
    src/core/network/bank_cards.h
    src/core/network/bank_cards.cpp
    src/core/network/conversation_actions.h
    src/core/network/conversation_actions.cpp
    src/core/network/mute_snapshot.h
    src/core/network/presence.h
    src/core/network/presence.cpp
    src/core/network/server_settings.h
    src/core/network/server_settings.cpp
    src/core/network/friend_requests.h
    src/core/network/friend_requests.cpp
    src/core/network/poll_board.h
    src/core/network/poll_board.cpp
    src/core/network/people_finder.h
    src/core/network/people_finder.cpp
    src/core/network/blocked_users.h
    src/core/network/blocked_users.cpp
    src/core/network/read_state.h
    src/core/network/read_state.cpp
    src/core/network/held_notices.h
    src/core/network/held_notices.cpp
    src/core/network/reaction_board.h
    src/core/network/reaction_board.cpp
    src/core/network/message_removal.h
    src/core/network/message_removal.cpp
    src/core/network/shared_media.h
    src/core/network/shared_media.cpp
    src/core/network/user_profile.h
    src/core/network/user_profile.cpp
    src/core/network/qr_login.h
    src/core/network/qr_login.cpp
    src/core/network/link_opener.h
    src/core/network/link_opener.cpp
    src/core/network/composer_suggestions.h
    src/core/network/composer_suggestions.cpp
    src/core/network/file_transfers.h
    src/core/network/file_transfers.cpp
    src/core/network/media_saver.h
    src/core/network/media_saver.cpp
    src/core/network/gif_library.h
    src/core/network/gif_library.cpp
    src/core/network/linked_devices.h
    src/core/network/linked_devices.cpp
    src/core/network/reminder_board.h
    src/core/network/reminder_board.cpp
    src/core/network/pin_board.h
    src/core/network/pin_board.cpp
    src/core/sync/phone_backup_reader.h
    src/core/sync/phone_backup_reader.cpp
    src/core/sync/mobile_history_sync.cpp
    src/core/sync/mobile_history_sync_v1.cpp
    src/core/sync/mobile_history_sync_v2.cpp
    src/core/sync/mobile_history_sync_import.cpp
    src/core/offline/offline_store.h
    src/core/offline/offline_store.cpp
    src/core/offline/offline_store_merge.cpp
    src/core/offline/offline_store_messages.cpp
    src/core/offline/offline_store_raw.cpp
    src/core/offline/offline_store_reactions.cpp
    src/core/offline/offline_store_recall.cpp
    src/core/offline/offline_store_search.cpp
    src/core/offline/offline_backfill.h
    src/core/offline/offline_backfill.cpp
    src/core/offline/media_archive.h
    src/core/offline/media_archive.cpp
    src/core/offline/data_transfer.h
    src/core/offline/data_transfer.cpp
    src/core/offline/pc_backup_store.cpp
    src/core/network/zalo_api_client.h
    src/core/network/zalo_api_client.cpp
    src/core/network/zalo_session.h
    src/core/network/zalo_session.cpp
    src/core/network/zalo_session_api.cpp
    src/core/network/zalo_session_messages.cpp
    src/core/network/zalo_session_groups.cpp
    src/core/network/zalo_session_social.cpp
    src/core/network/zalo_session_media.cpp
    src/core/network/zalo_session_realtime.cpp
    src/core/network/session_vault.h
    src/core/network/session_vault.cpp
    src/core/network/protocol_health_check.h
    src/core/network/protocol_health_check.cpp
    src/core/network/zalo_account_state.h
    src/core/network/bank_card_json.h
    src/core/network/message_parse_helpers.h
    src/core/network/profile_json.h
    src/core/network/reaction_catalog.h
    src/core/network/zalo_client.h
    src/core/network/zalo_client.cpp
    src/core/network/zalo_client_messages.cpp
    src/core/network/incoming_batch.h
    src/core/network/incoming_batch.cpp
    src/core/network/message_parser.h
    src/core/network/message_parser.cpp
    src/core/network/zalo_client_message_helpers.cpp
    src/core/network/zalo_client_threads.cpp
    src/core/network/zalo_client_sync.cpp
    src/core/network/zalo_client_cache.cpp
    src/core/network/zalo_client_calls.cpp
    src/core/network/zalo_client_conversations.cpp
    src/core/network/zalo_client_profile.cpp
    src/core/network/zalo_client_settings.cpp
    src/core/network/update_controller.h
    src/core/network/update_controller.cpp
    src/core/network/zalo_client_social.cpp
    src/core/network/zalo_client_services.cpp
    src/core/network/hidden_chats.h
    src/core/network/hidden_chats.cpp
    src/core/views/bank_views.h
    src/core/views/bank_views.cpp
    src/core/views/chat_suggest_controller.h
    src/core/views/chat_suggest_controller.cpp
    src/core/views/chat_controller_views.h
    src/core/views/chat_controller_views.cpp
    src/core/views/conversation_info_view.h
    src/core/views/conversation_info_view.cpp
    src/core/views/label_views.h
    src/core/views/label_views.cpp
    src/core/views/notification_center_views.h
    src/core/views/notification_center_views.cpp
    src/core/views/sidebar_search_views.h
    src/core/views/sidebar_search_views.cpp
    src/core/views/conversation_selection.h
    src/core/views/conversation_selection.cpp
    src/core/views/message_selection.h
    src/core/views/message_selection.cpp
    src/core/platform/theme_manager.h
    src/core/platform/theme_manager.cpp
    src/core/platform/theme_manager_p.h
    src/core/platform/theme_palette.cpp
    src/core/platform/theme_color_math.h
    src/core/platform/theme_color_math.cpp
    src/core/platform/theme_fonts.cpp
    src/core/platform/theme_system_p.h
    src/core/platform/theme_system.cpp
    src/core/platform/text_utils.cpp
    src/core/platform/popup_placement.cpp
    src/core/platform/lazy_popup.h
    src/core/platform/lazy_popup.cpp
    src/core/platform/window_state_keeper.h
    src/core/platform/window_state_keeper.cpp
    src/core/platform/variant_roles.cpp
    src/core/platform/icon_image_provider.h
    src/core/platform/qr_image_provider.h
    src/core/platform/qr_image_provider.cpp
    src/core/platform/icon_image_provider.cpp
    src/core/platform/icon_paths.cpp
    src/core/platform/dependency_report.cpp
    src/core/platform/file_picker.h
    src/core/platform/file_picker.cpp
    src/core/paint/busy_arc_item.h
    src/core/paint/busy_arc_item.cpp
    src/core/paint/window_buffers.h
    src/core/paint/window_buffers.cpp
    src/core/paint/scene_paint.h
    src/core/paint/scene_paint.cpp
    src/core/paint/icon_item.h
    src/core/paint/icon_item.cpp
    src/core/paint/badge_item.h
    src/core/paint/badge_item.cpp
    src/core/paint/avatar_item.h
    src/core/paint/avatar_item.cpp
    src/core/paint/tween.h
    src/core/paint/tween.cpp
    src/core/paint/drawn_item.h
    src/core/paint/drawn_item.cpp
    src/core/paint/pressable_item.h
    src/core/paint/pressable_item.cpp
    src/core/paint/button_item.h
    src/core/paint/button_item.cpp
    src/core/paint/toggle_item.h
    src/core/paint/toggle_item.cpp
    src/core/paint/seek_bar_item.h
    src/core/paint/seek_bar_item.cpp
    src/core/paint/welcome_art_item.h
    src/core/paint/welcome_art_item.cpp
    src/core/paint/page_dots_item.h
    src/core/paint/page_dots_item.cpp
    src/core/paint/label_folder_item.h
    src/core/paint/label_folder_item.cpp
    src/core/paint/centered_flow_item.h
    src/core/paint/centered_flow_item.cpp
    src/core/paint/person_row_item.h
    src/core/paint/person_row_item.cpp
    src/core/paint/poll_option_item.h
    src/core/paint/poll_option_item.cpp
    src/core/paint/tile_row_item.h
    src/core/paint/tile_row_item.cpp
    src/core/paint/layer_tab_item.h
    src/core/paint/layer_tab_item.cpp
    src/core/paint/typing_dots_item.h
    src/core/paint/typing_dots_item.cpp
    src/core/paint/z_scroll.h
    src/core/paint/z_scroll.cpp
    src/core/paint/emoji_row_item.h
    src/core/paint/emoji_row_item.cpp
    src/core/paint/settings_row_item.h
    src/core/paint/settings_row_item.cpp
    src/core/paint/menu_row_item.h
    src/core/paint/menu_row_item.cpp
    src/core/paint/message_footer_item.h
    src/core/paint/message_footer_item.cpp
    src/core/paint/message_row_item.h
    src/core/paint/message_row_item.cpp
    src/core/paint/text_block.h
    src/core/paint/text_block.cpp
    src/core/paint/conversation_row_item.h
    src/core/paint/conversation_row_item.cpp
    src/core/views/annotation_canvas_item.h
    src/core/views/annotation_canvas_item.cpp
    src/core/views/hidden_pin_flow.h
    src/core/views/hidden_pin_flow.cpp
    src/core/views/ui_actions.h
    src/core/views/ui_actions.cpp
    src/core/views/forward_sender.h
    src/core/views/forward_sender.cpp
    src/core/views/scroll_reveal.h
    src/core/views/scroll_reveal.cpp
    src/core/platform/z_overlay.h
    src/core/platform/z_overlay.cpp
    src/core/platform/smooth_scroll.h
    src/core/platform/smooth_scroll.cpp
    src/app/qml_singletons.h
    src/app/qml_reg_models.h
    src/app/qml_reg_services.h
    src/app/qml_reg_views.h
)

if(ZALOS_PLATFORM_BACKEND STREQUAL "linux")
    list(APPEND ZALOS_APP_SOURCES
        src/core/platform/linux/desktop_notifications_linux.cpp
        src/core/platform/linux/file_picker_linux.cpp
        src/core/platform/linux/screenshot_service_linux.cpp
    )
elseif(ANDROID)
    list(APPEND ZALOS_APP_SOURCES
        src/core/platform/android/desktop_notifications_android.cpp
        src/core/platform/android/file_picker_android.cpp
        src/core/platform/stub/screenshot_service_stub.cpp
    )
else()
    list(APPEND ZALOS_APP_SOURCES
        src/core/platform/stub/desktop_notifications_stub.cpp
        src/core/platform/stub/file_picker_stub.cpp
        src/core/platform/stub/screenshot_service_stub.cpp
    )
endif()

qt_add_library(zalos_app STATIC ${ZALOS_APP_SOURCES})
set_target_properties(zalos_app PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(zalos_app PRIVATE $<$<CONFIG:Release>:-Os>)
endif()

set_source_files_properties(src/qml/common/Theme.qml src/qml/common/I18n.qml src/qml/common/UiWindow.qml src/qml/common/MediaSource.qml
    PROPERTIES
        QT_QML_SINGLETON_TYPE TRUE
)

set(ZALOS_QML_MODULE_OPTIONS)
if(NOT BUILD_TESTING AND Qt6_VERSION VERSION_GREATER_EQUAL 6.10)
    list(APPEND ZALOS_QML_MODULE_OPTIONS DISCARD_QML_CONTENTS)
endif()

file(GLOB ZALOS_BANK_LOGOS CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/banks/*.png")
qt_add_qml_module(zalos_app
    URI Zalos
    VERSION 1.0
    CLASS_NAME ZalosPlugin
    DEPENDENCIES QtQuick
    ${ZALOS_QML_MODULE_OPTIONS}
    QML_FILES
        src/qml/Main.qml
        src/qml/sidebar/NavigationRail.qml
        src/qml/sidebar/Sidebar.qml
        src/qml/sidebar/SidebarHeader.qml
        src/qml/sidebar/PanelSearchField.qml
        src/qml/sidebar/SidebarSelectionBar.qml
        src/qml/sidebar/ConversationContextMenus.qml
        src/qml/sidebar/BackgroundTaskBanner.qml
        src/qml/sidebar/SidebarFilterMenus.qml
        src/qml/sidebar/SidebarSearchHitDelegate.qml
        src/qml/sidebar/SidebarSearchResults.qml
        src/qml/sidebar/SidebarSearchTabs.qml
        src/qml/sidebar/SidebarLookupCard.qml
        src/qml/sidebar/ConversationRow.qml
        src/qml/auth/WelcomeArea.qml
        src/qml/chat/ChatArea.qml
        src/qml/chat/ChatPopups.qml
        src/qml/chat/ChatBackgroundLayers.qml
        src/qml/chat/ChatDropArea.qml
        src/qml/chat/ChatJumpButtons.qml
        src/qml/chat/ChatNoticeBar.qml
        src/qml/chat/ChatPhoneCardSuggest.qml
        src/qml/chat/ChatDraftAttachments.qml
        src/qml/chat/ChatSuggestPopup.qml
        src/qml/chat/ChatStickerSuggestStrip.qml
        src/qml/chat/ChatComposerBox.qml
        src/qml/chat/ChatComposerToolbar.qml
        src/qml/chat/ComposerSendButtons.qml
        src/qml/chat/ChatHeaderBar.qml
        src/qml/chat/ChatPinOverlay.qml
        src/qml/chat/ChatSearchBar.qml
        src/qml/chat/ChatMessageRow.qml
        src/qml/chat/ChatMessageActions.qml
        src/qml/chat/ChatMessageReactions.qml
        src/qml/chat/ChatQuickMessagePopup.qml
        src/qml/chat/DrawingBackgroundPopup.qml
        src/qml/chat/ChatReminderPopup.qml
        src/qml/chat/ChatMessageMenu.qml
        src/qml/chat/ChatTranslationBlock.qml
        src/qml/chat/ChatTranscriptBlock.qml
        src/qml/chat/ChatContactCard.qml
        src/qml/chat/ChatLinkCard.qml
        src/qml/chat/ChatBankCard.qml
        src/qml/chat/ChatBankNote.qml
        src/qml/chat/ChatDraftAttachmentsBar.qml
        src/qml/chat/ChatEcardCard.qml
        src/qml/chat/ChatEmptyState.qml
        src/qml/chat/ChatFileCard.qml
        src/qml/chat/ChatGifSuggestPopup.qml
        src/qml/chat/ChatHeaderMoreMenu.qml
        src/qml/chat/ChatMapPickerMenu.qml
        src/qml/chat/ChatMediaRunGrid.qml
        src/qml/chat/ChatMessageStatusRow.qml
        src/qml/chat/ChatPhotoBubble.qml
        src/qml/chat/ChatPinBar.qml
        src/qml/chat/PinListToggle.qml
        src/qml/chat/ChatQuickReactButton.qml
        src/qml/chat/ChatReactionPill.qml
        src/qml/chat/ChatReactionStrip.qml
        src/qml/chat/ChatReplyBar.qml
        src/qml/chat/ChatScheduledStrip.qml
        src/qml/chat/ChatSelectionBar.qml
        src/qml/chat/ChatTypingPill.qml
        src/qml/chat/ComposerBankChips.qml
        src/qml/chat/ComposerFontSizePopup.qml
        src/qml/chat/ComposerFormatToolbar.qml
        src/qml/chat/ComposerRecordingBar.qml
        src/qml/chat/ComposerTextColorPopup.qml
        src/qml/chat/ComposerUrgencyChip.qml
        src/qml/chat/ConversationInfoEditDialog.qml
        src/qml/chat/InfoMembersSection.qml
        src/qml/chat/InfoMemberRow.qml
        src/qml/chat/InfoReminderRow.qml
        src/qml/chat/InfoSectionHeader.qml
        src/qml/chat/InfoSharedPreviews.qml
        src/qml/chat/ReactionDetailsPopup.qml
        src/qml/chat/SeenByPopup.qml
        src/qml/chat/ChatLocationCard.qml
        src/qml/chat/ChatVoiceCard.qml
        src/qml/chat/ChatCallCard.qml
        src/qml/common/Theme.qml
        src/qml/common/UiWindow.qml
        src/qml/auth/LoginView.qml
        src/qml/settings/SettingsModal.qml
        src/qml/settings/SettingsDataTab.qml
        src/qml/settings/SettingsBackupDialog.qml
        src/qml/settings/SettingsPhoneSyncCard.qml
        src/qml/settings/SettingsPcBackupConsent.qml
        src/qml/settings/SettingsTransferStatus.qml
        src/qml/settings/ConversationStorageDialog.qml
        src/qml/settings/SettingsAboutTab.qml
        src/qml/settings/SettingsColorPickerPopup.qml
        src/qml/settings/SettingsScaleCard.qml
        src/qml/settings/SettingsGeneralTab.qml
        src/qml/settings/SettingsAppearanceTab.qml
        src/qml/settings/SettingsNavigationTab.qml
        src/qml/settings/SettingsConversationTab.qml
        src/qml/settings/SettingsCacheTab.qml
        src/qml/settings/SettingsCacheUsageCard.qml
        src/qml/settings/SettingsChatTab.qml
        src/qml/settings/SettingsNotificationsTab.qml
        src/qml/settings/SettingsPrivacyTab.qml
        src/qml/settings/SettingsSecurityTab.qml
        src/qml/settings/PasscodePopup.qml
        src/qml/settings/SettingsSectionTitle.qml
        src/qml/settings/SettingsSectionHint.qml
        src/qml/settings/SettingsMediaTile.qml
        src/qml/settings/SettingsTileFlow.qml
        src/qml/settings/SettingsRow.qml
        src/qml/settings/SettingsToggleRow.qml
        src/qml/settings/SettingsGroupCard.qml
        src/qml/settings/SettingsRestartCard.qml
        src/qml/settings/SettingsSegmentedBar.qml
        src/qml/settings/SettingsSegmentedOption.qml
        src/qml/settings/SettingsChatPreview.qml
        src/qml/settings/SettingsPreviewOption.qml
        src/qml/settings/SettingsThemeThumbnail.qml
        src/qml/settings/SettingsSoundPicker.qml
        src/qml/modals/UserProfileModal.qml
        src/qml/modals/UserProfileInfoRows.qml
        src/qml/modals/UserProfileAvatarHistory.qml
        src/qml/modals/UserProfileMutualGroups.qml
        src/qml/modals/UserProfileFooter.qml
        src/qml/modals/LabelMembersModal.qml
        src/qml/modals/AddToGroupsPopup.qml
        src/qml/modals/MyDocsProfileModal.qml
        src/qml/common/ZConfirmDialog.qml
        src/qml/modals/AddFriendModal.qml
        src/qml/modals/CreateGroupModal.qml
        src/qml/modals/GroupCallPickerModal.qml
        src/qml/chat/ConversationInfoPanel.qml
        src/qml/chat/ConversationInfoPopups.qml
        src/qml/chat/ConversationLeaveConfirmDialog.qml
        src/qml/chat/ConversationReminderDetailDialog.qml
        src/qml/chat/ConversationReminderEditorDialog.qml
        src/qml/chat/ConversationInfoDetailView.qml
        src/qml/chat/EmojiPickerPopup.qml
        src/qml/sidebar/ContactsView.qml
        src/qml/sidebar/ContactsCategoryPane.qml
        src/qml/common/BankLogo.qml
        src/qml/common/BankLogoImage.qml
        src/qml/common/ZQrCode.qml
        src/qml/common/ZQrPopup.qml
        src/qml/call/CallOverlay.qml
        src/qml/call/CallControlBar.qml
        src/qml/call/CallMiniStage.qml
        src/qml/call/CallDeviceMenu.qml
        src/qml/call/CallGroupGrid.qml
        src/qml/call/CallParticipantStrip.qml
        src/qml/call/CallScreenPicker.qml
        src/qml/call/CallVideoSlot.qml
        src/qml/chat/ChatJumpDownButton.qml
        src/qml/chat/ChatReactionJumpButton.qml
        src/qml/chat/ChatUnreadBar.qml
        src/qml/chat/ChatPollBlock.qml
        src/qml/chat/ComposerMoreMenu.qml
        src/qml/auth/LockScreen.qml
        src/qml/common/ZButton.qml
        src/qml/common/ZDivider.qml
        src/qml/common/ZIconButton.qml
        src/qml/common/ZBadge.qml
        src/qml/common/ZLinkText.qml
        src/qml/common/ZLoadingRow.qml
        src/qml/common/ZRichText.qml
        src/qml/common/ZLazyTip.qml
        src/qml/sidebar/SearchHitRow.qml
        src/qml/common/ZModalScrim.qml
        src/qml/common/ZModalCard.qml
        src/qml/common/ZSearchField.qml
        src/qml/common/ZPickRow.qml
        src/qml/common/ZPollOptionRow.qml
        src/qml/common/ZEmptyState.qml
        src/qml/settings/ShortcutsDialog.qml
        src/qml/common/ZTextField.qml
        src/qml/common/ZText.qml
        src/qml/common/ZEditMenu.qml
        src/qml/common/ZEditMenuTap.qml
        src/qml/common/ZComboBox.qml
        src/qml/modals/SyncPromptDialog.qml
        src/qml/modals/ForwardMessageModal.qml
        src/qml/modals/CreatePollModal.qml
        src/qml/modals/PollVoteDialog.qml
        src/qml/common/ZVideoView.qml
        src/qml/modals/GroupManageModal.qml
        src/qml/modals/GroupJoinModal.qml
        src/qml/modals/LabelManageModal.qml
        src/qml/common/UpdateBanner.qml
        src/qml/common/UndoBar.qml
        src/qml/common/FriendRequestToast.qml
        src/qml/common/WindowTitleBar.qml
        src/qml/common/WindowResizeFrame.qml
        src/qml/common/I18n.qml
        src/qml/common/ZMenuRow.qml
        src/qml/common/ZMenuDivider.qml
        src/qml/common/ZMenuHeader.qml
        src/qml/common/ZPopupMenu.qml
        src/qml/common/ZHoverCloseTimer.qml
        src/qml/common/ZHoverMenu.qml
        src/qml/common/ZSubMenu.qml
        src/qml/common/ZSubMenuRow.qml
        src/qml/common/ZPopup.qml
        src/qml/common/ZDialog.qml
        src/qml/common/ZScrollBar.qml
        src/qml/common/ZScrollView.qml
        src/qml/common/ZBusyIndicator.qml
        src/qml/common/ZSkeletonRows.qml
        src/qml/common/ZSlider.qml
        src/qml/common/ZSurface.qml
        src/qml/common/ZProgressBar.qml
        src/qml/common/ZTextArea.qml
        src/qml/common/ZTip.qml
        src/qml/common/ZKeyList.qml
        src/qml/common/ZMultiPickList.qml
        src/qml/chat/ImageViewer.qml
        src/qml/chat/ImageViewerAnnotateBar.qml
        src/qml/chat/ImageViewerThumbStrip.qml
        src/qml/common/ZSwitch.qml
        src/qml/common/ZCheckBox.qml
        src/qml/common/ZRadio.qml
        src/qml/common/ZRoundedImage.qml
        src/qml/common/MediaSource.qml
        src/qml/common/ZSticker.qml
        src/qml/modals/AppLinkPopup.qml
        src/qml/chat/HiddenPinPopup.qml
        src/qml/chat/PinTopicRow.qml
        src/qml/chat/PinDetailPopup.qml
        src/qml/chat/PinMoreButton.qml
        src/qml/sidebar/CloudView.qml
        src/qml/sidebar/NotificationCenterPane.qml
        src/qml/sidebar/LayerTab.qml
        src/qml/modals/KikiView.qml
        src/qml/modals/BankAccountsModal.qml
        src/qml/modals/BankAccountForm.qml
        src/qml/modals/BusinessToolsModal.qml
        src/qml/modals/BusinessToolsProfileTab.qml
        src/qml/modals/BusinessToolsCatalogTab.qml
        src/qml/modals/BusinessToolsAutoReplyTab.qml
        src/qml/modals/BusinessToolsPackageTab.qml
    RESOURCES
        assets/icons/zalos.svg
        assets/icons/zalos-symbolic.svg
        assets/emoticons/annoyed.svg
        assets/emoticons/bandit.svg
        assets/emoticons/bye.svg
        assets/emoticons/cat-smile.svg
        assets/emoticons/charred.svg
        assets/emoticons/clapping.svg
        assets/emoticons/cool-laugh.svg
        assets/emoticons/embarrassed.svg
        assets/emoticons/evil-grin.svg
        assets/emoticons/glare.svg
        assets/emoticons/hammered.svg
        assets/emoticons/headband.svg
        assets/emoticons/horror.svg
        assets/emoticons/nose-pick.svg
        assets/emoticons/nosebleed.svg
        assets/emoticons/pacman.svg
        assets/emoticons/panic.svg
        assets/emoticons/question.svg
        assets/emoticons/shout.svg
        assets/emoticons/shy.svg
        assets/emoticons/slapped.svg
        assets/emoticons/smoking.svg
        assets/emoticons/sulk.svg
        assets/emoticons/wipe.svg
        assets/emoticons/wobbly.svg
        assets/banks/banks.json
        ${ZALOS_BANK_LOGOS}
)

target_include_directories(zalos_app PUBLIC
    src/app src/core/paint src/core/views src/core/models src/core/call src/core/offline src/core/network src/core/platform src/core/media
    src
    src/core
    ${LZMA_INCLUDE_DIRS}
)
target_compile_definitions(zalos_app PUBLIC ZALOS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    ZALOS_APP_VERSION="${PROJECT_VERSION}")
if(BUILD_TESTING)
    target_compile_definitions(zalos_app PUBLIC ZALOS_CALL_BUILD_PATH="$<TARGET_FILE:zalos-call>")
endif()
target_precompile_headers(zalos_app PRIVATE src/core/pch.h)
if(ZALOS_UNITY_BUILD AND NOT ZALOS_COVERAGE)
    set_target_properties(zalos_app PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE ${ZALOS_UNITY_BATCH_SIZE})
endif()

option(ZALOS_QML_AOT "Compile QML bindings to C++ (ties the binary to the build's Qt minor version)" ON)
option(ZALOS_AOT_VALIDATION "Check compiled QML against the running Qt (turn off only for clean builds with a bundled Qt)" ON)
if(NOT BUILD_TESTING AND NOT ZALOS_SANITIZE AND NOT ZALOS_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(zalos_app PRIVATE -fno-rtti)
endif()
if(ZALOS_QML_AOT)
    if(NOT ZALOS_AOT_VALIDATION AND Qt6_VERSION VERSION_GREATER_EQUAL 6.12)
        set_property(TARGET zalos_app PROPERTY QT_QMLCACHEGEN_ARGUMENTS "--no-aot-validation")
    else()
        set_property(TARGET zalos_app PROPERTY QT_QMLCACHEGEN_ARGUMENTS)
    endif()
else()
    set_target_properties(zalos_app PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
endif()

target_link_libraries(zalos_app PUBLIC
    zalos_core_common
)
if(ANDROID)
    target_link_libraries(zalos_app PUBLIC Qt6::Widgets)
endif()

qt_add_executable(zalos src/main.cpp src/app/app_bootstrap.h src/app/app_bootstrap.cpp)
if(ANDROID)
    set_target_properties(zalos PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging/android"
        QT_ANDROID_PACKAGE_NAME "dev.cpfriend1721994.zalos"
        # The call engines are exec()'d from nativeLibraryDir; they must be
        # extracted from the APK (extractNativeLibs / useLegacyPackaging).
        QT_ANDROID_LEGACY_PACKAGING TRUE
        QT_ANDROID_APP_NAME "Zalos"
        QT_ANDROID_APP_ICON "zalos"
        QT_ANDROID_VERSION_CODE "1"
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_MIN_SDK_VERSION "26"
        QT_ANDROID_EXTRA_LIBS "/opt/zalos-android-sysroot/lib/libssl_3.so;/opt/zalos-android-sysroot/lib/libcrypto_3.so;/opt/zalos-android-sysroot/lib/libopenh264.so;/opt/zalos-android-sysroot/lib/libavutil.so;/opt/zalos-android-sysroot/lib/libswresample.so;/opt/zalos-android-sysroot/lib/libswscale.so;/opt/zalos-android-sysroot/lib/libavcodec.so;/opt/zalos-android-sysroot/lib/libavformat.so"
    )
endif()
set_target_properties(zalos PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(zalos PRIVATE $<$<CONFIG:Release>:-Os>)
endif()
target_link_libraries(zalos PRIVATE zalos_app zalos_appplugin)
if(ZALOS_USE_MIMALLOC AND NOT ZALOS_SANITIZE)
    find_package(Threads REQUIRED)
    add_library(zalos_mimalloc OBJECT third_party/mimalloc/src/static.c)
    set_target_properties(zalos_mimalloc PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        INTERPROCEDURAL_OPTIMIZATION OFF
    )
    target_include_directories(zalos_mimalloc PRIVATE third_party/mimalloc/include)
    target_compile_definitions(zalos_mimalloc PRIVATE MI_MALLOC_OVERRIDE=1 MI_STATIC_LIB=1 MI_DEBUG=0 NDEBUG
        MI_DEFAULT_ARENA_EAGER_COMMIT=0
        MI_DEFAULT_ARENA_RESERVE=32768L
        MI_DEFAULT_PAGE_FULL_RETAIN=0
        MI_DEFAULT_ALLOW_THP=0)
    target_compile_options(zalos_mimalloc PRIVATE -O2 -fno-builtin-malloc -Wno-unused-function -Wno-unused-parameter)
    target_sources(zalos PRIVATE $<TARGET_OBJECTS:zalos_mimalloc>)
    target_compile_definitions(zalos PRIVATE ZALOS_HAS_MIMALLOC=1)
    target_link_libraries(zalos PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
    message(STATUS "Allocator: embedded mimalloc (static override)")
endif()
if(DISCARD_QML_CONTENTS IN_LIST ZALOS_QML_MODULE_OPTIONS)
    target_compile_definitions(zalos PRIVATE ZALOS_QML_SOURCES_DISCARDED)
endif()

if(UNIX AND NOT APPLE)
    target_link_options(zalos PRIVATE -Wl,--as-needed -Wl,-z,relro,-z,now)
endif()

if(ANDROID)
    install(TARGETS zalos LIBRARY DESTINATION .)
else()
    install(TARGETS zalos
        BUNDLE DESTINATION .
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()

if(ANDROID)
    # Android ships the call engines as exec-able "lib*.so" binaries in the
    # APK's native lib dir (Android permits exec() from nativeLibraryDir).
    set(ZCALL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(ZCALL_BUILD_ENGINE ON CACHE BOOL "" FORCE)
    set(ZCALL_BUILD_AUDIO ON CACHE BOOL "" FORCE)
    add_subdirectory(engines/zcall-cpp)
    set(ZALOS_ANDROID_ENGINE_DIR "${CMAKE_BINARY_DIR}/android-engines")
    file(MAKE_DIRECTORY "${ZALOS_ANDROID_ENGINE_DIR}")
    add_custom_target(zalos_android_engines ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:zalos-call>" "${ZALOS_ANDROID_ENGINE_DIR}/libzalos-call.so"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:zalos-call-audio>" "${ZALOS_ANDROID_ENGINE_DIR}/libzalos-call-audio.so"
        DEPENDS zalos-call zalos-call-audio
        VERBATIM)
    add_dependencies(zalos zalos_android_engines)
    set_property(TARGET zalos APPEND PROPERTY
        QT_ANDROID_EXTRA_LIBS
            "${CMAKE_BINARY_DIR}/android-engines/libzalos-call.so"
            "${CMAKE_BINARY_DIR}/android-engines/libzalos-call-audio.so")
else()
    set(ZCALL_BUILD_TESTS ${BUILD_TESTING} CACHE BOOL "" FORCE)
    add_subdirectory(engines/zcall-cpp)
    add_custom_target(zalos_call_audio_beside_engine ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:zalos-call-audio> $<TARGET_FILE_DIR:zalos-call>
        DEPENDS zalos-call zalos-call-audio
        VERBATIM)
endif()

install(FILES assets/zalos.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
)

install(FILES assets/metainfo/io.github.cpfriend1721994.zalos.metainfo.xml
    DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo
)

install(FILES assets/icons/zalos.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
)

install(FILES assets/fonts/TwemojiMozilla.ttf assets/fonts/TwemojiMozilla-CC-BY-4.0.txt assets/fonts/NotoSans-VF.ttf assets/fonts/NotoSans-OFL.txt
    DESTINATION ${CMAKE_INSTALL_DATADIR}/zalos/fonts
)

install(FILES LICENSE THIRD_PARTY_NOTICES.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/zalos
)

install(DIRECTORY licenses/
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/zalos/licenses
)

if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test QuickTest CorePrivate QmlPrivate)

    add_library(zalos_test_pch OBJECT tests/test_pch.cpp)
    target_compile_definitions(zalos_test_pch PUBLIC ZALOS_BUILD_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    target_include_directories(zalos_test_pch PUBLIC .)
    target_link_libraries(zalos_test_pch PUBLIC zalos_app Qt6::Test)
    target_precompile_headers(zalos_test_pch PRIVATE src/core/pch.h)

    function(zalos_add_unit_test name)
        cmake_parse_arguments(PARSE_ARGV 1 ARG "NO_PCH;APP_DEFINES" "" "INCLUDE_DIRS;LIBS")
        if(ARG_UNPARSED_ARGUMENTS)
            message(FATAL_ERROR "zalos_add_unit_test(${name}): unexpected arguments: ${ARG_UNPARSED_ARGUMENTS}")
        endif()
        add_executable(${name} tests/${name}.cpp)
        target_include_directories(${name} PRIVATE src src/core ${ARG_INCLUDE_DIRS})
        target_link_libraries(${name} PRIVATE zalos_core_common Qt6::Core Qt6::Test ${ARG_LIBS})
        if(NOT ARG_NO_PCH)
            target_precompile_headers(${name} REUSE_FROM zalos_test_pch)
        endif()
        if(ARG_APP_DEFINES)
            target_compile_definitions(${name} PRIVATE
                ZALOS_BUILD_DIR="${CMAKE_CURRENT_BINARY_DIR}"
                ZALOS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
                ZALOS_APP_VERSION="${PROJECT_VERSION}"
                ZALOS_CALL_BUILD_PATH="$<TARGET_FILE:zalos-call>")
        endif()
        add_test(NAME ${name} COMMAND ${name})
    endfunction()

    zalos_add_unit_test(test_pc_backup APP_DEFINES LIBS OpenSSL::Crypto)
    zalos_add_unit_test(test_crypto APP_DEFINES
        INCLUDE_DIRS ${LZMA_INCLUDE_DIRS}
        LIBS OpenSSL::Crypto ${LZMA_LIBRARIES} PkgConfig::ZSTD ${CMAKE_DL_LIBS})

    zalos_add_unit_test(test_qr_encoder APP_DEFINES)
    zalos_add_unit_test(test_models APP_DEFINES LIBS Qt6::Qml)
    zalos_add_unit_test(test_chat_scroll_policy)

    zalos_add_unit_test(test_protocol APP_DEFINES LIBS OpenSSL::Crypto ZLIB::ZLIB)
    zalos_add_unit_test(test_errors APP_DEFINES)
    zalos_add_unit_test(test_message_translator NO_PCH INCLUDE_DIRS tests LIBS Qt6::Network Qt6::Qml)
    zalos_add_unit_test(test_sync_v2 APP_DEFINES LIBS OpenSSL::Crypto PkgConfig::ZSTD)

    foreach(zalos_test IN ITEMS test_pc_transfer test_e2e test_qr_login test_fuzz test_spec)
        add_executable(${zalos_test} tests/${zalos_test}.cpp)
        target_link_libraries(${zalos_test} PRIVATE zalos_test_pch)
        target_precompile_headers(${zalos_test} REUSE_FROM zalos_test_pch)
    endforeach()
    add_test(NAME test_pc_transfer COMMAND test_pc_transfer)
    add_test(NAME test_e2e COMMAND test_e2e)
    add_test(NAME test_qr_login COMMAND test_qr_login)
    if(ZALOS_PLATFORM_BACKEND STREQUAL "linux")
        add_executable(test_mpris_bus tests/test_mpris_bus.cpp)
        target_link_libraries(test_mpris_bus PRIVATE zalos_test_pch)
        target_precompile_headers(test_mpris_bus REUSE_FROM zalos_test_pch)
        add_test(NAME test_mpris_bus COMMAND dbus-run-session -- $<TARGET_FILE:test_mpris_bus>)
    endif()
    add_test(NAME test_fuzz COMMAND test_fuzz)
    add_test(NAME test_spec COMMAND test_spec)
    zalos_add_unit_test(test_ws_codec NO_PCH INCLUDE_DIRS tests LIBS Qt6::Network OpenSSL::Crypto)
    zalos_add_unit_test(test_realtime_socket NO_PCH INCLUDE_DIRS tests LIBS Qt6::Network OpenSSL::Crypto)
    add_executable(test_sqlite_db tests/test_sqlite_db.cpp)
    target_link_libraries(test_sqlite_db PRIVATE zalos_core_common Qt6::Core Qt6::Test)
    if(ZALOS_SQLITE_INCLUDE_DIR)
        target_include_directories(test_sqlite_db PRIVATE ${ZALOS_SQLITE_INCLUDE_DIR})
    else()
        target_compile_definitions(test_sqlite_db PRIVATE ZALOS_SYSTEM_SQLITE=1)
    endif()
    target_compile_definitions(test_sqlite_db PRIVATE ZALOS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME test_sqlite_db COMMAND test_sqlite_db)
    if(TARGET zalos_mimalloc)
        add_executable(test_allocator tests/test_allocator.cpp $<TARGET_OBJECTS:zalos_mimalloc>)
        target_link_libraries(test_allocator PRIVATE zalos_core_common Qt6::Core Qt6::Test Threads::Threads ${CMAKE_DL_LIBS})
        add_test(NAME test_allocator COMMAND test_allocator)
    endif()

    add_executable(test_system
        tests/test_system.cpp
        tests/test_system_ui.cpp
        tests/test_system_chat.cpp
        tests/test_system_chat_store.cpp
        tests/test_system_chat_search.cpp
        tests/test_system_chat_shell.cpp
        tests/test_system_chat_render.cpp
        tests/test_system_chat_sidebar.cpp
        tests/test_system_chat_unread.cpp
        tests/test_system_chat_messages.cpp
        tests/test_system_chat_network.cpp
        tests/test_system_chat_composer.cpp
        tests/test_system_chat_controller.cpp
        tests/test_system_chat_reactions.cpp
        tests/test_system_social.cpp
        tests/test_system_data.cpp
        tests/test_system_call.cpp
        tests/test_system_platform.cpp
    )
    if(NOT DEFINED ZALOS_HEAVY_TEST_JOBS)
        cmake_host_system_information(RESULT zalos_host_mem_mib QUERY TOTAL_PHYSICAL_MEMORY)
        math(EXPR ZALOS_HEAVY_TEST_JOBS "${zalos_host_mem_mib} / 2048")
        if(ZALOS_HEAVY_TEST_JOBS LESS 1)
            set(ZALOS_HEAVY_TEST_JOBS 1)
        endif()
    endif()
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS zalos_heavy_tests=${ZALOS_HEAVY_TEST_JOBS})
    set_target_properties(test_system PROPERTIES JOB_POOL_COMPILE zalos_heavy_tests)
    add_dependencies(test_system zalos)
    target_precompile_headers(test_system REUSE_FROM zalos_test_pch)
    target_link_libraries(test_system PRIVATE zalos_test_pch zalos_appplugin Qt6::QuickTest Qt6::CorePrivate Qt6::QmlPrivate)
    add_test(NAME test_system_ui_0 COMMAND test_system --suite=ui --shard=0/4)
    add_test(NAME test_system_ui_1 COMMAND test_system --suite=ui --shard=1/4)
    add_test(NAME test_system_ui_2 COMMAND test_system --suite=ui --shard=2/4)
    add_test(NAME test_system_ui_3 COMMAND test_system --suite=ui --shard=3/4)
    add_test(NAME test_system_chat_0 COMMAND test_system --suite=chat --shard=0/3)
    add_test(NAME test_system_chat_1 COMMAND test_system --suite=chat --shard=1/3)
    add_test(NAME test_system_chat_2 COMMAND test_system --suite=chat --shard=2/3)
    add_test(NAME test_system_social COMMAND test_system --suite=social)
    add_test(NAME test_system_data_0 COMMAND test_system --suite=data --shard=0/2)
    add_test(NAME test_system_data_1 COMMAND test_system --suite=data --shard=1/2)
    add_test(NAME test_system_call COMMAND test_system --suite=call)
    add_test(NAME test_system_platform COMMAND test_system --suite=platform)
    add_test(NAME test_system_scaled_slices COMMAND test_system --suite=platform testSlicedBoxLeavesNoPopupGhost)
    set_tests_properties(test_system_scaled_slices PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1.25")
    add_test(NAME test_system_partial_repaint COMMAND test_system --suite=chat --shard=0/3 testPartialRepaintMatchesFullRepaint)
    set_tests_properties(test_system_partial_repaint PROPERTIES
        ENVIRONMENT "QT_SCALE_FACTOR=1.25;QSG_SOFTWARE_RENDERER_FORCE_PARTIAL_UPDATES=1")
    add_executable(test_qml_gates "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_qml_gates.cpp")
    set_target_properties(test_qml_gates PROPERTIES AUTOMOC ON)
    target_link_libraries(test_qml_gates PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
    target_compile_definitions(test_qml_gates PRIVATE
        ZALOS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        ZALOS_BUILD_DIR="${CMAKE_CURRENT_BINARY_DIR}"
        ZALOS_AOT_MIN=100.0)
    add_dependencies(test_qml_gates zalos)
    add_test(NAME qml_style_lint COMMAND test_qml_gates qmlStyle)
    add_test(NAME qml_aot_coverage COMMAND test_qml_gates qmlAotCoverage)
    add_test(NAME qml_startup_modules COMMAND test_qml_gates startupModules)
    add_test(NAME cpp_invariants COMMAND test_qml_gates cppInvariants)
    add_test(NAME core_layers COMMAND test_qml_gates coreLayers)
    add_test(NAME text_invariants COMMAND test_qml_gates textInvariants)
    find_program(ZALOS_CPPCHECK cppcheck)
    if(ZALOS_CPPCHECK)
        set(ZALOS_CPPCHECK_CACHE "${CMAKE_CURRENT_BINARY_DIR}/cppcheck-cache")
        file(MAKE_DIRECTORY "${ZALOS_CPPCHECK_CACHE}")
        add_test(NAME cppcheck_core COMMAND ${ZALOS_CPPCHECK} -j4 --cppcheck-build-dir=${ZALOS_CPPCHECK_CACHE}
            --std=c++20 --library=qt --library=posix
            --enable=warning,portability --inline-suppr --suppress=missingIncludeSystem --suppress=unmatchedSuppression
            --suppressions-list=${CMAKE_CURRENT_SOURCE_DIR}/tests/cppcheck.suppressions
            --error-exitcode=1 --max-configs=1 -I ${CMAKE_CURRENT_SOURCE_DIR}/src -I ${CMAKE_CURRENT_SOURCE_DIR}/src/core
            "-DZALOS_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"" "-DZALOS_APP_VERSION=\"${PROJECT_VERSION}\"" "-DZALOS_CALL_BUILD_PATH=\"zalos-call\""
            "-DQML_NAMED_ELEMENT(x)=" "-DQML_ATTACHED(x)=" "-DQML_UNCREATABLE(x)=" "-DQML_ANONYMOUS="
            ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
        set_tests_properties(cppcheck_core PROPERTIES PROCESSORS 4)
    endif()
    add_test(NAME ui_visual_diff COMMAND test_qml_gates uiVisualDiff)

    add_test(NAME cli_accepts_force_sync_v2 COMMAND zalos --force-sync-v2 --version)
    set_tests_properties(cli_accepts_force_sync_v2 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

