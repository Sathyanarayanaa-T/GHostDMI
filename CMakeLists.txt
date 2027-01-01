cmake_minimum_required(VERSION 3.24)

# Guard older transitive FetchContent subprojects under CMake 4.x.
if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
endif()

project(ghostdmi
    VERSION 0.1.0
    DESCRIPTION "Possess your TV. (C++20 WebRTC host daemon)"
    LANGUAGES CXX
)

# ------------------------------------------------------------------------------
# Language & global compiler settings
# ------------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8 /Zc:__cplusplus /permissive-)
    add_compile_definitions(NOMINMAX)
endif()

# ------------------------------------------------------------------------------
# Options
# ------------------------------------------------------------------------------
option(GHOSTDMI_BUILD_TESTS "Build GHostDMI GoogleTest suites" ON)
option(GHOSTDMI_BUILD_SPIKES "Build standalone validation spikes" ON)
option(GHOSTDMI_ENABLE_SYNTHETIC_MODE "Enable --synthetic test streaming mode in ghostdmi daemon" ON)
option(GHOSTDMI_WINDOWS_PORTABLE_INSTALL "Install flat portable layout on Windows (ghostdmi.exe + web/ at prefix root)" ON)
option(GHOSTDMI_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(GHOSTDMI_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)
option(GHOSTDMI_ENABLE_TSAN "Enable ThreadSanitizer" OFF)

if(GHOSTDMI_ENABLE_TSAN AND (GHOSTDMI_ENABLE_ASAN OR GHOSTDMI_ENABLE_UBSAN))
    message(FATAL_ERROR "TSan cannot be combined with ASan or UBSan")
endif()

# ------------------------------------------------------------------------------
# Sanitizers (applied to GHostDMI targets; keep clean separation from third-party)
# ------------------------------------------------------------------------------
add_library(ghostdmi_warnings INTERFACE)
add_library(ghostdmi_sanitizers INTERFACE)

if(MSVC)
    target_compile_options(ghostdmi_warnings INTERFACE /W4)
else()
    target_compile_options(ghostdmi_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

set(_ghostdmi_san_flags "")
if(GHOSTDMI_ENABLE_ASAN)
    list(APPEND _ghostdmi_san_flags -fsanitize=address -fno-omit-frame-pointer)
endif()
if(GHOSTDMI_ENABLE_UBSAN)
    list(APPEND _ghostdmi_san_flags -fsanitize=undefined -fno-omit-frame-pointer)
endif()
if(GHOSTDMI_ENABLE_TSAN)
    list(APPEND _ghostdmi_san_flags -fsanitize=thread -fno-omit-frame-pointer)
endif()

if(_ghostdmi_san_flags AND NOT MSVC)
    # Apply to GHostDMI targets cleanly; pass linker flags so sanitizer runtimes link.
    target_compile_options(ghostdmi_sanitizers INTERFACE ${_ghostdmi_san_flags})
    target_link_options(ghostdmi_sanitizers INTERFACE ${_ghostdmi_san_flags})
    # Also instrument FetchContent targets under TSan/ASan so cross-boundary std::mutex/allocs stay clean.
    add_compile_options(${_ghostdmi_san_flags})
    add_link_options(${_ghostdmi_san_flags})
endif()

# ------------------------------------------------------------------------------
# Dependencies: FetchContent (libdatachannel, GoogleTest)
# ------------------------------------------------------------------------------
include(FetchContent)

# libdatachannel (WebRTC UDP/SRTP + WebSocket stack, no monolithic libwebrtc)
set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
set(NO_TESTS ON CACHE BOOL "" FORCE)
set(NO_MEDIA OFF CACHE BOOL "" FORCE)
set(NO_WEBSOCKET OFF CACHE BOOL "" FORCE)
set(USE_GNUTLS OFF CACHE BOOL "" FORCE)
set(USE_NICE OFF CACHE BOOL "" FORCE)
set(PREFER_SYSTEM_LIB OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    libdatachannel
    GIT_REPOSITORY https://github.com/paullouisageneau/libdatachannel.git
    GIT_TAG v0.25.0
    GIT_SHALLOW TRUE
    GIT_SUBMODULES_RECURSE TRUE
)
FetchContent_MakeAvailable(libdatachannel)

if(GHOSTDMI_BUILD_TESTS)
    include(CTest)
    enable_testing()

    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK ON CACHE BOOL "" FORCE)

    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.18.0
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(googletest)
    include(GoogleTest)
endif()

# ------------------------------------------------------------------------------
# Dependencies: FFmpeg, Opus, OpenSSL, PipeWire (pkg-config / dynamic-load safe)
# Never hard-link libcuda or libnvidia-encode anywhere in GHostDMI.
# ------------------------------------------------------------------------------
find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)

add_library(ghostdmi_ffmpeg INTERFACE)
add_library(ghostdmi_opus INTERFACE)
add_library(ghostdmi_pipewire_headers INTERFACE)

if(NOT WIN32)
    find_package(PkgConfig REQUIRED)

    pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
        libavcodec
        libavutil
        libswscale
        libswresample
    )
    target_link_libraries(ghostdmi_ffmpeg INTERFACE PkgConfig::FFMPEG)

    pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
    target_link_libraries(ghostdmi_opus INTERFACE PkgConfig::OPUS)

    # PipeWire is exposed as headers-only here; platform adapters load dynamically
    # or link strictly inside src/platform/linux/ (never leaking into src/core/).
    pkg_check_modules(PIPEWIRE QUIET libpipewire-0.3 libspa-0.2)
    if(PIPEWIRE_FOUND)
        target_include_directories(ghostdmi_pipewire_headers SYSTEM INTERFACE ${PIPEWIRE_INCLUDE_DIRS})
        target_compile_definitions(ghostdmi_pipewire_headers INTERFACE GHOSTDMI_HAS_PIPEWIRE=1)
    else()
        target_compile_definitions(ghostdmi_pipewire_headers INTERFACE GHOSTDMI_HAS_PIPEWIRE=0)
    endif()
else()
    # Windows discovery via FFMPEG_ROOT / OPUS_ROOT / pkg-config (e.g. vcpkg).
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(FFMPEG QUIET IMPORTED_TARGET libavcodec libavutil libswscale libswresample)
        pkg_check_modules(OPUS QUIET IMPORTED_TARGET opus)
    endif()

    if(TARGET PkgConfig::FFMPEG)
        target_link_libraries(ghostdmi_ffmpeg INTERFACE PkgConfig::FFMPEG)
    else()
        find_path(FFMPEG_INCLUDE_DIR libavcodec/avcodec.h HINTS "$ENV{FFMPEG_ROOT}/include" "${FFMPEG_ROOT}/include")
        find_library(AVCODEC_LIB NAMES avcodec HINTS "$ENV{FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/lib")
        find_library(AVUTIL_LIB NAMES avutil HINTS "$ENV{FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/lib")
        find_library(SWSCALE_LIB NAMES swscale HINTS "$ENV{FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/lib")
        find_library(SWRESAMPLE_LIB NAMES swresample HINTS "$ENV{FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/lib")
        if(NOT FFMPEG_INCLUDE_DIR OR NOT AVCODEC_LIB OR NOT AVUTIL_LIB)
            message(FATAL_ERROR "FFmpeg libraries not found. Set FFMPEG_ROOT or install via vcpkg.")
        endif()
        target_include_directories(ghostdmi_ffmpeg SYSTEM INTERFACE ${FFMPEG_INCLUDE_DIR})
        target_link_libraries(ghostdmi_ffmpeg INTERFACE ${AVCODEC_LIB} ${AVUTIL_LIB} ${SWSCALE_LIB} ${SWRESAMPLE_LIB})
    endif()

    if(TARGET PkgConfig::OPUS)
        target_link_libraries(ghostdmi_opus INTERFACE PkgConfig::OPUS)
    else()
        find_path(OPUS_INCLUDE_DIR opus/opus.h HINTS "$ENV{OPUS_ROOT}/include" "${OPUS_ROOT}/include")
        find_library(OPUS_LIB NAMES opus HINTS "$ENV{OPUS_ROOT}/lib" "${OPUS_ROOT}/lib")
        if(NOT OPUS_INCLUDE_DIR OR NOT OPUS_LIB)
            message(FATAL_ERROR "libopus not found. Set OPUS_ROOT or install via vcpkg.")
        endif()
        target_include_directories(ghostdmi_opus SYSTEM INTERFACE ${OPUS_INCLUDE_DIR})
        target_link_libraries(ghostdmi_opus INTERFACE ${OPUS_LIB})
    endif()
endif()

# Shared dependency bundle for GHostDMI daemon and smoke tests.
add_library(ghostdmi_media_deps INTERFACE)
target_link_libraries(ghostdmi_media_deps INTERFACE
    LibDataChannel::LibDataChannel
    ghostdmi_ffmpeg
    ghostdmi_opus
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads
)

# ------------------------------------------------------------------------------
# Phase 1 shared platform-agnostic core library
# ------------------------------------------------------------------------------
add_library(ghostdmi_core STATIC
    src/core/latency_histogram.cpp
    src/core/telemetry.cpp
    src/core/bitrate_controller.cpp
    src/core/pipeline_coordinator.cpp
)
target_include_directories(ghostdmi_core
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(ghostdmi_core
    PUBLIC Threads::Threads
    PRIVATE ghostdmi_warnings ghostdmi_sanitizers
)

# ------------------------------------------------------------------------------
# Phase 2 platform-agnostic encoding engine & runtime GPU prober
# ------------------------------------------------------------------------------
add_library(ghostdmi_codec STATIC
    src/codec/h264_annexb.cpp
    src/codec/encoder_config.cpp
    src/codec/hardware_prober.cpp
    src/codec/ffmpeg_video_encoder.cpp
    src/codec/opus_audio_encoder.cpp
)
target_include_directories(ghostdmi_codec
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(ghostdmi_codec
    PUBLIC ghostdmi_core
    PRIVATE ghostdmi_ffmpeg ghostdmi_opus ghostdmi_warnings ghostdmi_sanitizers
)

# ------------------------------------------------------------------------------
# Phase 3 platform-agnostic WebRTC transport & signaling server
# ------------------------------------------------------------------------------
add_library(ghostdmi_net STATIC
    src/net/sdp_profile.cpp
    src/net/signaling_protocol.cpp
    src/net/signaling_socket.cpp
    src/net/signaling_http.cpp
    src/net/control_protocol.cpp
    src/net/control_server.cpp
    src/net/http_static.cpp
    src/net/tls_cert.cpp
    src/net/webrtc_transport.cpp
    src/net/signaling_server.cpp
)
target_include_directories(ghostdmi_net
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(ghostdmi_net
    PUBLIC
        ghostdmi_core
        ghostdmi_codec
        LibDataChannel::LibDataChannel
        OpenSSL::SSL
        OpenSSL::Crypto
        Threads::Threads
    PRIVATE
        ghostdmi_warnings
        ghostdmi_sanitizers
)
if(WIN32)
    target_link_libraries(ghostdmi_net PUBLIC ws2_32 iphlpapi)
endif()

# ------------------------------------------------------------------------------
# Headless synthetic test fakes (shared by test suites and optional daemon mode)
# ------------------------------------------------------------------------------
if(GHOSTDMI_BUILD_TESTS OR GHOSTDMI_ENABLE_SYNTHETIC_MODE)
    add_library(ghostdmi_test_fakes STATIC
        tests/fakes/synthetic_video_capture.cpp
        tests/fakes/synthetic_audio_capture.cpp
    )
    target_include_directories(ghostdmi_test_fakes
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tests
    )
    target_link_libraries(ghostdmi_test_fakes
        PUBLIC ghostdmi_core
        PRIVATE ghostdmi_warnings ghostdmi_sanitizers
    )
endif()

# ------------------------------------------------------------------------------
# Phase 4 Linux capture adapter (strictly gated to Linux)
# ------------------------------------------------------------------------------
set(GHOSTDMI_HAS_LINUX_CAPTURE OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    pkg_check_modules(GHOSTDMI_PIPEWIRE REQUIRED libpipewire-0.3 libspa-0.2)
    pkg_check_modules(GHOSTDMI_LIBSYSTEMD REQUIRED libsystemd)
    pkg_check_modules(GHOSTDMI_LIBDRM REQUIRED libdrm)

    add_library(ghostdmi_platform_linux STATIC
        src/platform/linux/spa_format_parser.cpp
        src/platform/linux/portal_token_store.cpp
        src/platform/linux/dmabuf_fallback.cpp
        src/platform/linux/firewall_manager.cpp
        src/platform/linux/xdg_portal_session.cpp
        src/platform/linux/pipewire_video_capture.cpp
        src/platform/linux/pipewire_audio_capture.cpp
    )
    target_include_directories(ghostdmi_platform_linux
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_include_directories(ghostdmi_platform_linux SYSTEM PRIVATE
        ${GHOSTDMI_PIPEWIRE_INCLUDE_DIRS}
        ${GHOSTDMI_LIBSYSTEMD_INCLUDE_DIRS}
        ${GHOSTDMI_LIBDRM_INCLUDE_DIRS}
    )
    target_compile_definitions(ghostdmi_platform_linux PRIVATE
        GHOSTDMI_HAS_LINUX_CAPTURE=1
    )
    target_link_libraries(ghostdmi_platform_linux
        PUBLIC
            ghostdmi_core
            ghostdmi_codec
        PRIVATE
            ${GHOSTDMI_PIPEWIRE_LIBRARIES}
            ${GHOSTDMI_LIBSYSTEMD_LIBRARIES}
            ${GHOSTDMI_LIBDRM_LIBRARIES}
            ghostdmi_warnings
            ghostdmi_sanitizers
    )
    target_link_directories(ghostdmi_platform_linux PRIVATE
        ${GHOSTDMI_PIPEWIRE_LIBRARY_DIRS}
        ${GHOSTDMI_LIBSYSTEMD_LIBRARY_DIRS}
        ${GHOSTDMI_LIBDRM_LIBRARY_DIRS}
    )
    set(GHOSTDMI_HAS_LINUX_CAPTURE ON)
endif()

# ------------------------------------------------------------------------------
# Phase 6 Windows OS-agnostic helper core (built & tested on BOTH Linux & Windows)
# ------------------------------------------------------------------------------
add_library(ghostdmi_platform_windows_core STATIC
    src/platform/windows/dxgi_cursor_compositor.cpp
    src/platform/windows/dxgi_display_selector.cpp
    src/platform/windows/dxgi_recovery_state.cpp
    src/platform/windows/wasapi_resampler.cpp
)
target_include_directories(ghostdmi_platform_windows_core
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(ghostdmi_platform_windows_core
    PUBLIC ghostdmi_core
    PRIVATE ghostdmi_warnings ghostdmi_sanitizers
)

# ------------------------------------------------------------------------------
# Phase 6 Windows capture adapter (strictly gated to Windows / WIN32)
# ------------------------------------------------------------------------------
set(GHOSTDMI_HAS_WINDOWS_CAPTURE OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    add_library(ghostdmi_platform_windows STATIC
        src/platform/windows/dxgi_video_capture.cpp
        src/platform/windows/wasapi_audio_capture.cpp
    )
    target_include_directories(ghostdmi_platform_windows
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_definitions(ghostdmi_platform_windows PRIVATE
        GHOSTDMI_HAS_WINDOWS_CAPTURE=1
    )
    target_link_libraries(ghostdmi_platform_windows
        PUBLIC
            ghostdmi_platform_windows_core
            ghostdmi_core
            ghostdmi_codec
        PRIVATE
            d3d11
            dxgi
            ole32
            propsys
            avrt
            uuid
            ghostdmi_warnings
            ghostdmi_sanitizers
    )
    set(GHOSTDMI_HAS_WINDOWS_CAPTURE ON)
endif()

# ------------------------------------------------------------------------------
# Daemon executable (Phase 3 synthetic + Phase 4 Linux + Phase 6 Windows capture)
# ------------------------------------------------------------------------------
add_executable(ghostdmi src/main.cpp)
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/ghostdmi.rc")
    target_sources(ghostdmi PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/ghostdmi.rc")
endif()
target_compile_definitions(ghostdmi PRIVATE
    GHOSTDMI_DEFAULT_WEB_DIR="web"
    GHOSTDMI_ENABLE_SYNTHETIC_MODE=$<IF:$<BOOL:${GHOSTDMI_ENABLE_SYNTHETIC_MODE}>,1,0>
    GHOSTDMI_HAS_LINUX_CAPTURE=$<IF:$<BOOL:${GHOSTDMI_HAS_LINUX_CAPTURE}>,1,0>
    GHOSTDMI_HAS_WINDOWS_CAPTURE=$<IF:$<BOOL:${GHOSTDMI_HAS_WINDOWS_CAPTURE}>,1,0>
)
target_link_libraries(ghostdmi PRIVATE
    ghostdmi_core
    ghostdmi_codec
    ghostdmi_net
    ghostdmi_warnings
    ghostdmi_sanitizers
)
if(GHOSTDMI_ENABLE_SYNTHETIC_MODE)
    target_link_libraries(ghostdmi PRIVATE ghostdmi_test_fakes)
endif()
if(GHOSTDMI_HAS_LINUX_CAPTURE)
    target_link_libraries(ghostdmi PRIVATE ghostdmi_platform_linux)
endif()
if(GHOSTDMI_HAS_WINDOWS_CAPTURE)
    target_link_libraries(ghostdmi PRIVATE ghostdmi_platform_windows)
endif()

# ------------------------------------------------------------------------------
# Phase 0 standalone LG webOS WebRTC validation spike
# ------------------------------------------------------------------------------
if(GHOSTDMI_BUILD_SPIKES AND NOT WIN32)
    add_subdirectory(spikes/webos_webrtc_probe)
endif()

# ------------------------------------------------------------------------------
# Tests
# ------------------------------------------------------------------------------
if(GHOSTDMI_BUILD_TESTS)
    add_executable(ghostdmi_smoke_tests tests/unit/test_phase0_smoke.cpp)
    target_link_libraries(ghostdmi_smoke_tests PRIVATE
        ghostdmi_media_deps
        ghostdmi_warnings
        ghostdmi_sanitizers
        GTest::gtest_main
    )
    gtest_discover_tests(ghostdmi_smoke_tests
        PROPERTIES LABELS "unit;sanitizer"
    )

    add_executable(ghostdmi_core_tests
        tests/unit/test_spsc_ring_buffer.cpp
        tests/unit/test_pipeline_coordinator.cpp
        tests/unit/test_synthetic_fakes.cpp
        tests/unit/test_network_config.cpp
        tests/unit/test_latency_histogram.cpp
        tests/unit/test_bitrate_controller.cpp
        tests/unit/test_telemetry.cpp
    )
    target_link_libraries(ghostdmi_core_tests PRIVATE
        ghostdmi_core
        ghostdmi_test_fakes
        ghostdmi_warnings
        ghostdmi_sanitizers
        GTest::gtest_main
    )
    gtest_discover_tests(ghostdmi_core_tests
        PROPERTIES LABELS "unit;sanitizer"
    )

    add_executable(ghostdmi_codec_unit_tests
        tests/unit/test_h264_annexb.cpp
        tests/unit/test_encoder_config_and_prober.cpp
        tests/unit/test_opus_audio_encoder.cpp
    )
    target_link_libraries(ghostdmi_codec_unit_tests PRIVATE
        ghostdmi_codec
        ghostdmi_warnings
        ghostdmi_sanitizers
        GTest::gtest_main
    )
    gtest_discover_tests(ghostdmi_codec_unit_tests
        PROPERTIES LABELS "unit;sanitizer"
    )

    add_executable(ghostdmi_codec_integration_tests
        tests/integration/test_codec_integration.cpp
    )
    target_link_libraries(ghostdmi_codec_integration_tests PRIVATE
        ghostdmi_codec
        ghostdmi_test_fakes
        ghostdmi_ffmpeg
        ghostdmi_opus
        ghostdmi_warnings
        ghostdmi_sanitizers
        GTest::gtest_main
    )
    gtest_discover_tests(ghostdmi_codec_integration_tests
        PROPERTIES LABELS "integration;sanitizer"
    )

    add_executable(ghostdmi_codec_hil_tests
        tests/integration/test_codec_hil.cpp
    )
    target_link_libraries(ghostdmi_codec_hil_tests PRIVATE
        ghostdmi_codec
        ghostdmi_test_fakes
        ghostdmi_warnings
        ghostdmi_sanitizers
        GTest::gtest_main
    )
    gtest_discover_tests(ghostdmi_codec_hil_tests
        PROPERTIES LABELS "hil"
    )

    add_executable(ghostdmi_net_unit_tests
        tests/unit/test_rtp_timestamp.cpp
        tests/unit/test_signaling_protocol.cpp
        tests/unit/test_signaling_http.cpp
        tests/unit/test_control_protocol.cpp
        tests/unit/test_http_static.cpp
        tests/unit/test_webrtc_config_and_sdp.cpp
    )
    target_link_libraries(ghostdmi_net_unit_tests PRIVATE
        ghostdmi_net
        ghostdmi_warnings
        ghostdmi_sanitizers
        GTest::gtest_main
    )
    gtest_discover_tests(ghostdmi_net_unit_tests
        PROPERTIES LABELS "unit;sanitizer"
    )

    add_executable(ghostdmi_net_integration_tests
        tests/integration/test_webrtc_loopback.cpp
        tests/integration/test_phase5_fault_injection.cpp
        tests/integration/test_control_server.cpp
    )
    target_link_libraries(ghostdmi_net_integration_tests PRIVATE
        ghostdmi_net
        ghostdmi_test_fakes
        ghostdmi_warnings
        ghostdmi_sanitizers
        GTest::gtest_main
    )
    gtest_discover_tests(ghostdmi_net_integration_tests
        PROPERTIES LABELS "integration;sanitizer"
    )

    # Phase 6 pure OS-agnostic Windows helper tests (run on both Linux and Windows).
    add_executable(ghostdmi_windows_unit_tests
        tests/unit/test_dxgi_cursor_compositor.cpp
        tests/unit/test_dxgi_display_selector.cpp
        tests/unit/test_dxgi_recovery_state.cpp
        tests/unit/test_wasapi_resampler.cpp
    )
    target_link_libraries(ghostdmi_windows_unit_tests PRIVATE
        ghostdmi_platform_windows_core
        ghostdmi_warnings
        ghostdmi_sanitizers
        GTest::gtest_main
    )
    gtest_discover_tests(ghostdmi_windows_unit_tests
        PROPERTIES LABELS "unit;sanitizer"
    )

    if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND GHOSTDMI_HAS_WINDOWS_CAPTURE)
        add_executable(ghostdmi_windows_hil_tests
            tests/integration/test_windows_capture_hil.cpp
        )
        target_link_libraries(ghostdmi_windows_hil_tests PRIVATE
            ghostdmi_platform_windows
            ghostdmi_codec
            ghostdmi_warnings
            ghostdmi_sanitizers
        )
        add_test(
            NAME ghostdmi_windows_capture_hil
            COMMAND $<TARGET_FILE:ghostdmi_windows_hil_tests>
        )
        set_tests_properties(ghostdmi_windows_capture_hil PROPERTIES
            LABELS "hil"
            SKIP_RETURN_CODE 77
            TIMEOUT 120
        )
    endif()

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        if(GHOSTDMI_HAS_LINUX_CAPTURE)
            add_executable(ghostdmi_linux_unit_tests
                tests/unit/test_spa_format_parser.cpp
                tests/unit/test_portal_token_store.cpp
                tests/unit/test_dmabuf_fallback.cpp
                tests/unit/test_firewall_manager.cpp
                tests/unit/test_linux_capture_raii.cpp
            )
            target_include_directories(ghostdmi_linux_unit_tests SYSTEM PRIVATE
                ${GHOSTDMI_PIPEWIRE_INCLUDE_DIRS}
                ${GHOSTDMI_LIBDRM_INCLUDE_DIRS}
            )
            target_link_libraries(ghostdmi_linux_unit_tests PRIVATE
                ghostdmi_platform_linux
                ghostdmi_warnings
                ghostdmi_sanitizers
                GTest::gtest_main
            )
            gtest_discover_tests(ghostdmi_linux_unit_tests
                PROPERTIES LABELS "unit;sanitizer"
            )

            add_executable(ghostdmi_linux_integration_tests
                tests/integration/test_pipewire_audio_loopback.cpp
            )
            target_link_libraries(ghostdmi_linux_integration_tests PRIVATE
                ghostdmi_platform_linux
                ghostdmi_warnings
                ghostdmi_sanitizers
            )
            add_test(
                NAME ghostdmi_pipewire_audio_loopback
                COMMAND $<TARGET_FILE:ghostdmi_linux_integration_tests>
            )
            set_tests_properties(ghostdmi_pipewire_audio_loopback PROPERTIES
                LABELS "integration;sanitizer"
                SKIP_RETURN_CODE 77
                TIMEOUT 30
            )

            add_executable(ghostdmi_linux_hil_tests
                tests/integration/test_linux_capture_hil.cpp
            )
            target_link_libraries(ghostdmi_linux_hil_tests PRIVATE
                ghostdmi_platform_linux
                ghostdmi_warnings
                ghostdmi_sanitizers
            )
            add_test(
                NAME ghostdmi_linux_capture_hil
                COMMAND $<TARGET_FILE:ghostdmi_linux_hil_tests>
            )
            set_tests_properties(ghostdmi_linux_capture_hil PROPERTIES
                LABELS "hil"
                SKIP_RETURN_CODE 77
                TIMEOUT 120
            )
        endif()

        find_program(READELF_EXECUTABLE readelf)
        if(READELF_EXECUTABLE)
            add_test(
                NAME ghostdmi_linkage_audit
                COMMAND ${CMAKE_COMMAND}
                    -DREADELF=${READELF_EXECUTABLE}
                    -DBINARY=$<TARGET_FILE:ghostdmi>
                    -P ${CMAKE_SOURCE_DIR}/cmake/CheckNoProprietaryLinkage.cmake
            )
            set_tests_properties(ghostdmi_linkage_audit PROPERTIES LABELS "unit")

            add_test(
                NAME ghostdmi_codec_linkage_audit
                COMMAND ${CMAKE_COMMAND}
                    -DREADELF=${READELF_EXECUTABLE}
                    -DBINARY=$<TARGET_FILE:ghostdmi_codec_integration_tests>
                    -P ${CMAKE_SOURCE_DIR}/cmake/CheckNoProprietaryLinkage.cmake
            )
            set_tests_properties(ghostdmi_codec_linkage_audit PROPERTIES LABELS "unit")

            add_test(
                NAME ghostdmi_net_linkage_audit
                COMMAND ${CMAKE_COMMAND}
                    -DREADELF=${READELF_EXECUTABLE}
                    -DBINARY=$<TARGET_FILE:ghostdmi_net_integration_tests>
                    -P ${CMAKE_SOURCE_DIR}/cmake/CheckNoProprietaryLinkage.cmake
            )
            set_tests_properties(ghostdmi_net_linkage_audit PROPERTIES LABELS "unit")

            if(TARGET ghostdmi_linux_integration_tests)
                add_test(
                    NAME ghostdmi_linux_linkage_audit
                    COMMAND ${CMAKE_COMMAND}
                        -DREADELF=${READELF_EXECUTABLE}
                        -DBINARY=$<TARGET_FILE:ghostdmi_linux_integration_tests>
                        -P ${CMAKE_SOURCE_DIR}/cmake/CheckNoProprietaryLinkage.cmake
                )
                set_tests_properties(ghostdmi_linux_linkage_audit PROPERTIES LABELS "unit")
            endif()
        endif()

        find_program(PYTHON3_EXECUTABLE python3)
        if(PYTHON3_EXECUTABLE)
            find_program(BASH_EXECUTABLE bash)
            if(BASH_EXECUTABLE)
                add_test(
                    NAME ghostdmi_firewall_scripts
                    COMMAND ${PYTHON3_EXECUTABLE}
                        ${CMAKE_SOURCE_DIR}/tests/unit/test_firewall_scripts.py
                        --scripts-dir ${CMAKE_SOURCE_DIR}/scripts/linux
                )
                set_tests_properties(ghostdmi_firewall_scripts PROPERTIES
                    LABELS "unit"
                    SKIP_RETURN_CODE 77
                    TIMEOUT 30
                )
            endif()

            add_test(
                NAME ghostdmi_e2e_webrtc
                COMMAND ${PYTHON3_EXECUTABLE}
                    ${CMAKE_SOURCE_DIR}/tests/e2e/test_webrtc_e2e.py
                    --binary $<TARGET_FILE:ghostdmi>
                    --web-dir ${CMAKE_SOURCE_DIR}/web
            )
            set_tests_properties(ghostdmi_e2e_webrtc PROPERTIES
                LABELS "e2e"
                SKIP_RETURN_CODE 77
                TIMEOUT 60
            )

            add_test(
                NAME ghostdmi_e2e_latency_smoke
                COMMAND ${PYTHON3_EXECUTABLE}
                    ${CMAKE_SOURCE_DIR}/tests/e2e/benchmark_latency.py
                    --binary $<TARGET_FILE:ghostdmi>
                    --web-dir ${CMAKE_SOURCE_DIR}/web
                    --no-browser
                    --duration-sec 5
                    --interval-sec 1
                    --warmup-sec 1
            )
            set_tests_properties(ghostdmi_e2e_latency_smoke PROPERTIES
                LABELS "e2e"
                SKIP_RETURN_CODE 77
                TIMEOUT 30
            )

            add_test(
                NAME ghostdmi_e2e_control_ui
                COMMAND ${PYTHON3_EXECUTABLE}
                    ${CMAKE_SOURCE_DIR}/tests/e2e/test_control_ui_e2e.py
                    --binary $<TARGET_FILE:ghostdmi>
                    --web-dir ${CMAKE_SOURCE_DIR}/web
            )
            set_tests_properties(ghostdmi_e2e_control_ui PROPERTIES
                LABELS "e2e"
                SKIP_RETURN_CODE 77
                TIMEOUT 45
            )
        endif()
    endif()
endif()

# ------------------------------------------------------------------------------
# Phase 7 install rules (native self-contained prefix; matches ResolveDefaultWebDir)
# ------------------------------------------------------------------------------
include(GNUInstallDirs)

if(WIN32 AND GHOSTDMI_WINDOWS_PORTABLE_INSTALL)
    install(TARGETS ghostdmi
        RUNTIME DESTINATION .
        COMPONENT ghostdmi
    )
    install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/web/
        DESTINATION web
        COMPONENT ghostdmi
    )
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/README.md
        DESTINATION .
        COMPONENT ghostdmi
    )
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE)
        install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE
            DESTINATION .
            COMPONENT ghostdmi
        )
    endif()
else()
    install(TARGETS ghostdmi
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        COMPONENT ghostdmi
    )
    install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/web/
        DESTINATION ${CMAKE_INSTALL_DATADIR}/ghostdmi/web
        COMPONENT ghostdmi
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        install(PROGRAMS
            ${CMAKE_CURRENT_SOURCE_DIR}/scripts/linux/ghostdmi-firewall.sh
            ${CMAKE_CURRENT_SOURCE_DIR}/scripts/linux/run-with-firewall.sh
            DESTINATION ${CMAKE_INSTALL_DATADIR}/ghostdmi
            COMPONENT ghostdmi
        )
        install(FILES
            ${CMAKE_CURRENT_SOURCE_DIR}/scripts/linux/ghostdmi.service.example
            DESTINATION ${CMAKE_INSTALL_DATADIR}/ghostdmi
            COMPONENT ghostdmi
        )
    endif()
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/README.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR}
        COMPONENT ghostdmi
    )
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE)
        install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE
            DESTINATION ${CMAKE_INSTALL_DOCDIR}
            COMPONENT ghostdmi
        )
    endif()
endif()
