# SPDX-License-Identifier: BSD-3-Clause
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(Threads REQUIRED)

option(ZALOS_SYSTEM_OPUS "Link the call audio engine against the system libopus instead of the bundled 1.6.1" OFF)
set(ZALOS_OPUS_PREBUILT_LIB "" CACHE FILEPATH "Path to a prebuilt static libopus.a matching third_party/opus")
if(NOT ZALOS_OPUS_PREBUILT_LIB AND DEFINED ENV{ZALOS_OPUS_PREBUILT_LIB})
    set(ZALOS_OPUS_PREBUILT_LIB "$ENV{ZALOS_OPUS_PREBUILT_LIB}")
endif()
set(ZALOS_OPUS_JOBS "" CACHE STRING "Parallel build jobs for bundled Opus")

if(ZALOS_SYSTEM_OPUS)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(ZALOS_OPUS REQUIRED IMPORTED_TARGET opus)
    set(ZALOS_OPUS_TARGET PkgConfig::ZALOS_OPUS)
elseif(ZALOS_OPUS_PREBUILT_LIB AND EXISTS "${ZALOS_OPUS_PREBUILT_LIB}")
    set(ZALOS_OPUS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/opus")
    add_library(zalos_opus_static STATIC IMPORTED GLOBAL)
    set_target_properties(zalos_opus_static PROPERTIES
        IMPORTED_LOCATION "${ZALOS_OPUS_PREBUILT_LIB}"
        INTERFACE_INCLUDE_DIRECTORIES "${ZALOS_OPUS_SOURCE_DIR}/include")
    set(ZALOS_OPUS_TARGET zalos_opus_static)
else()
    include(ExternalProject)
    set(ZALOS_OPUS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/opus")
    set(ZALOS_OPUS_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/opus-build")
    set(ZALOS_OPUS_LIBRARY "${ZALOS_OPUS_BUILD_DIR}/libopus.a")
    set(ZALOS_OPUS_EXTRA_ARGS)
    if(CMAKE_TOOLCHAIN_FILE)
        list(APPEND ZALOS_OPUS_EXTRA_ARGS -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE})
    endif()
    if(CMAKE_CROSSCOMPILING)
        list(APPEND ZALOS_OPUS_EXTRA_ARGS
            -DCMAKE_SYSTEM_NAME=${CMAKE_SYSTEM_NAME}
            -DCMAKE_SYSTEM_PROCESSOR=${CMAKE_SYSTEM_PROCESSOR})
    endif()
    if(CMAKE_SIZEOF_VOID_P EQUAL 4 AND CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
        list(APPEND ZALOS_OPUS_EXTRA_ARGS -DOPUS_DISABLE_INTRINSICS=ON)
    endif()
    set(ZALOS_OPUS_BUILD_ARGS --parallel)
    if(ZALOS_OPUS_JOBS)
        list(APPEND ZALOS_OPUS_BUILD_ARGS ${ZALOS_OPUS_JOBS})
    elseif("$ENV{ZALOS_EMULATED}" STREQUAL "1")
        list(APPEND ZALOS_OPUS_BUILD_ARGS 5)
    endif()
    ExternalProject_Add(zalos_opus_bundled
        SOURCE_DIR "${ZALOS_OPUS_SOURCE_DIR}"
        BINARY_DIR "${ZALOS_OPUS_BUILD_DIR}"
        INSTALL_COMMAND ""
        BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> ${ZALOS_OPUS_BUILD_ARGS}
        CMAKE_ARGS
            -DCMAKE_BUILD_TYPE=Release
            -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
            -DCMAKE_POSITION_INDEPENDENT_CODE=ON
            -DOPUS_BUILD_SHARED_LIBRARY=OFF
            -DOPUS_BUILD_PROGRAMS=OFF
            -DOPUS_BUILD_TESTING=OFF
            -DOPUS_INSTALL_PKG_CONFIG_MODULE=OFF
            -DOPUS_INSTALL_CMAKE_CONFIG_MODULE=OFF
            -DOPUS_DRED=OFF
            -DOPUS_OSCE=OFF
            ${ZALOS_OPUS_EXTRA_ARGS}
        BUILD_BYPRODUCTS "${ZALOS_OPUS_LIBRARY}")
    add_library(zalos_opus_static STATIC IMPORTED GLOBAL)
    set_target_properties(zalos_opus_static PROPERTIES
        IMPORTED_LOCATION "${ZALOS_OPUS_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${ZALOS_OPUS_SOURCE_DIR}/include")
    set(ZALOS_OPUS_TARGET zalos_opus_static)
endif()

set(ZCALL_AUDIO_BACKEND "auto" CACHE STRING "Call audio backend: auto, linux, miniaudio")
if(ZCALL_AUDIO_BACKEND STREQUAL "auto")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(ZCALL_AUDIO_BACKEND "linux")
    else()
        set(ZCALL_AUDIO_BACKEND "miniaudio")
    endif()
endif()
if(NOT ZCALL_AUDIO_BACKEND STREQUAL "linux" AND NOT ZCALL_AUDIO_BACKEND STREQUAL "miniaudio")
    message(FATAL_ERROR "Invalid ZCALL_AUDIO_BACKEND='${ZCALL_AUDIO_BACKEND}' (expected auto, linux, or miniaudio)")
endif()

set(ZCALL_AUDIO_SOURCES
    src/clip_guard.h
    src/devices.h
    src/diag.cpp
    src/diag.h
    src/dsp.cpp
    src/dsp.h
    src/dump.cpp
    src/dump.h
    src/recorder.cpp
    src/recorder.h
    src/jitter.cpp
    src/jitter.h
    src/log.cpp
    src/log.h
    src/opus_api.cpp
    src/opus_api.h
    src/options.cpp
    src/options.h
    src/playout.cpp
    src/playout.h
    src/pulse_api.h
    src/sink.h
    src/spsc_ring.h
    src/subprocess.h
    src/wire.cpp
    src/wire.h
)
if(ZCALL_AUDIO_BACKEND STREQUAL "linux")
    list(APPEND ZCALL_AUDIO_SOURCES
        src/clip_guard.cpp
        src/devices.cpp
        src/pulse_api.cpp
        src/sink.cpp
        src/subprocess.cpp
    )
else()
    list(APPEND ZCALL_AUDIO_SOURCES src/miniaudio_backend.cpp)
endif()

add_library(zcall_audio_core STATIC ${ZCALL_AUDIO_SOURCES})
target_include_directories(zcall_audio_core PUBLIC src)
if(ZCALL_AUDIO_BACKEND STREQUAL "miniaudio")
    target_include_directories(zcall_audio_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/miniaudio")
endif()
target_compile_features(zcall_audio_core PUBLIC cxx_std_17)
target_compile_options(zcall_audio_core PRIVATE -Wall -Wextra)
if(ANDROID)
    target_sources(zcall_audio_core PRIVATE src/android_audio.cpp)
    target_link_libraries(zcall_audio_core PUBLIC aaudio)
    target_compile_definitions(zcall_audio_core PUBLIC ZALOS_PLATFORM_ANDROID)
endif()
target_link_libraries(zcall_audio_core PUBLIC Qt6::Core Threads::Threads ${CMAKE_DL_LIBS} ${ZALOS_OPUS_TARGET} m)
if(TARGET zalos_opus_bundled)
    add_dependencies(zcall_audio_core zalos_opus_bundled)
endif()

add_executable(zalos-call-audio src/main.cpp)
target_compile_options(zalos-call-audio PRIVATE -Wall -Wextra)
target_link_libraries(zalos-call-audio PRIVATE zcall_audio_core)
target_link_options(zalos-call-audio PRIVATE -Wl,--exclude-libs,ALL)

install(TARGETS zalos-call-audio RUNTIME DESTINATION "${ZCALL_LIBEXEC_DIR}")

if(ZCALL_BUILD_TESTS)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../tests/audio ${CMAKE_CURRENT_BINARY_DIR}/tests)
endif()
