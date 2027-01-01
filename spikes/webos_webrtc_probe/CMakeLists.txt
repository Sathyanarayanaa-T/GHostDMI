add_executable(webos_webrtc_probe main.cpp)

target_link_libraries(webos_webrtc_probe PRIVATE
    ghostdmi_media_deps
    ghostdmi_warnings
    ghostdmi_sanitizers
)

target_compile_definitions(webos_webrtc_probe PRIVATE
    GHOSTDMI_PROBE_DEFAULT_WEB_DIR="${CMAKE_CURRENT_SOURCE_DIR}/web"
)
