#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/network_config.hpp"

namespace ghostdmi::net {

/// Complete editable daemon configuration exposed by the loopback Host Control UI.
/// Every CLI `--` flag maps directly to a field here.
struct ControlStreamConfig {
    bool synthetic = false;
    bool enable_http = true;
    bool enable_tls = true;
    bool lan_only = true;
    bool require_auth = true;
    bool allow_takeover = false;
    std::string auth_token;
    bool force_shm = false;
    bool no_audio = false;
    std::string bind_address = "0.0.0.0";
    std::string web_dir = "web";
    std::string portal_token_path;
    std::string audio_target;
    std::string display_id;
    uint16_t http_port = 8080;
    uint16_t https_port = 8443;
    uint16_t rtc_port_begin = 50000;
    uint16_t rtc_port_end = 50031;
    std::string profile = "auto";
    std::string encoder = "auto";
    uint32_t width = 1920;
    uint32_t height = 1080;
    uint32_t fps = 60;
    uint32_t bitrate_kbps = 18000;
    uint32_t duration_sec = 0;
    bool manage_firewall = false; // Linux ufw via pkexec (never sudo inside daemon)
};

struct ControlFirewallSubnet {
    std::string cidr;
    std::string iface;
    bool is_rfc1918 = false;
    bool allowed_with_opt_in = false;
};

struct ControlFirewallStatus {
    std::string platform;          // linux | windows | other
    std::string backend;           // ufw | windows-netsh | none
    bool available = false;
    bool pkexec_available = false;
    bool managed_active = false;
    bool needs_allow_non_lan = false;
    std::string last_error;
    std::string manual_open_cmd;
    std::string manual_close_cmd;
    std::vector<ControlFirewallSubnet> subnets;
};

struct ControlDisplayItem {
    std::string id;
    std::string friendly_name;
    uint32_t width = 0;
    uint32_t height = 0;
    int32_t desktop_left = 0;
    int32_t desktop_top = 0;
    bool is_primary = false;
    bool is_attached = true;
};

struct ControlFeatures {
    bool synthetic_mode = false;
    bool linux_capture = false;
    bool windows_capture = false;
};

struct ControlStatusSnapshot {
    std::string state = "stopped"; // stopped | starting | waiting_for_viewer | streaming | stopping | error
    std::string last_error;
    std::string platform;          // linux | windows | other
    std::string mode_label;
    std::string active_auth_token; // Current live pairing token (when running & auth enabled)
    bool portal_token_exists = false;
    std::string portal_token_path;
    std::vector<std::string> http_urls;
    std::vector<std::string> https_urls;
    std::string metrics_url;
    uint16_t bound_http_port = 0;
    uint16_t bound_https_port = 0;
    uint16_t control_port = 0;
    ControlFeatures features{};
    ControlStreamConfig config{};
    std::string telemetry_json;    // Pre-serialized JSON from TelemetryRegistry (or "{}")
};

struct ControlConfigParseResult {
    ControlStreamConfig config{};
    std::string error_field;
    std::string error_message;
    [[nodiscard]] bool ok() const noexcept { return error_message.empty(); }
};

/// Validates a `ControlStreamConfig` and returns a plain-language error on failure.
[[nodiscard]] ControlConfigParseResult ValidateControlConfig(const ControlStreamConfig& cfg);

/// Parses a JSON object patch onto `base` and validates the resulting config.
/// Unknown keys are rejected with a clear message to prevent silent misconfiguration.
[[nodiscard]] ControlConfigParseResult ApplyControlConfigJsonPatch(
    const ControlStreamConfig& base,
    std::string_view json_body);

/// Escapes a UTF-8 string for safe JSON emission.
[[nodiscard]] std::string ControlJsonEscape(std::string_view text);

/// Serializes `ControlStreamConfig` as JSON.
[[nodiscard]] std::string SerializeControlConfigJson(const ControlStreamConfig& cfg);

/// Serializes `ControlStatusSnapshot` as JSON.
[[nodiscard]] std::string SerializeControlStatusJson(const ControlStatusSnapshot& snap);

/// Serializes display list payload for `GET /api/displays`.
[[nodiscard]] std::string SerializeControlDisplaysJson(
    std::string_view platform,
    std::string_view mode,
    bool portal_token_exists,
    std::string_view portal_token_path,
    const std::vector<ControlDisplayItem>& displays,
    std::string_view note);

/// Serializes firewall status payload for `GET /api/firewall`.
[[nodiscard]] std::string SerializeControlFirewallJson(const ControlFirewallStatus& fw);

/// Injects the CSRF token placeholder inside `control.html`.
[[nodiscard]] std::string InjectCsrfToken(std::string_view html_template,
                                          std::string_view csrf_token);

} // namespace ghostdmi::net
