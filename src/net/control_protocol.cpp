#include "net/control_protocol.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <limits>
#include <optional>
#include <sstream>

#include "net/sdp_profile.hpp"

namespace ghostdmi::net {
namespace {

void SkipWs(std::string_view s, std::size_t& pos) noexcept {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) {
        ++pos;
    }
}

bool AppendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7FU) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0x10FFFFU) {
        out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
        return false;
    }
    return true;
}

bool ParseHex4(std::string_view s, std::size_t pos, uint32_t& out) noexcept {
    if (pos + 4 > s.size()) {
        return false;
    }
    uint32_t val = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        const char ch = s[pos + i];
        val <<= 4U;
        if (ch >= '0' && ch <= '9') {
            val |= static_cast<uint32_t>(ch - '0');
        } else if (ch >= 'a' && ch <= 'f') {
            val |= static_cast<uint32_t>(ch - 'a' + 10);
        } else if (ch >= 'A' && ch <= 'F') {
            val |= static_cast<uint32_t>(ch - 'A' + 10);
        } else {
            return false;
        }
    }
    out = val;
    return true;
}

std::optional<std::string> ParseJsonString(std::string_view s, std::size_t& pos) {
    SkipWs(s, pos);
    if (pos >= s.size() || s[pos] != '"') {
        return std::nullopt;
    }
    ++pos;
    std::string out;
    while (pos < s.size()) {
        const char ch = s[pos++];
        if (ch == '"') {
            return out;
        }
        if (ch == '\\') {
            if (pos >= s.size()) {
                return std::nullopt;
            }
            const char esc = s[pos++];
            switch (esc) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!ParseHex4(s, pos, cp)) {
                        return std::nullopt;
                    }
                    pos += 4;
                    if (!AppendUtf8(out, cp)) {
                        return std::nullopt;
                    }
                    break;
                }
                default:
                    return std::nullopt;
            }
        } else {
            if (static_cast<unsigned char>(ch) < 0x20U) {
                return std::nullopt;
            }
            out.push_back(ch);
        }
    }
    return std::nullopt;
}

std::optional<bool> ParseJsonBool(std::string_view s, std::size_t& pos) {
    SkipWs(s, pos);
    if (s.substr(pos, 4) == "true") {
        pos += 4;
        return true;
    }
    if (s.substr(pos, 5) == "false") {
        pos += 5;
        return false;
    }
    return std::nullopt;
}

std::optional<uint64_t> ParseJsonUint(std::string_view s, std::size_t& pos) {
    SkipWs(s, pos);
    if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) {
        return std::nullopt;
    }
    const std::size_t start = pos;
    while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
        ++pos;
    }
    // Reject trailing fractional/exponent parts on integer fields.
    if (pos < s.size() && (s[pos] == '.' || s[pos] == 'e' || s[pos] == 'E')) {
        return std::nullopt;
    }
    uint64_t val = 0;
    const auto res = std::from_chars(s.data() + start, s.data() + pos, val);
    if (res.ec != std::errc{} || res.ptr != s.data() + pos) {
        return std::nullopt;
    }
    return val;
}

bool IsValidEncoderName(std::string_view name) noexcept {
    constexpr std::string_view kAllowed[] = {
        "auto", "nvenc", "h264_nvenc", "vaapi", "h264_vaapi",
        "amf", "h264_amf", "qsv", "h264_qsv", "libx264", "x264",
    };
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    for (const auto a : kAllowed) {
        if (lower == a) {
            return true;
        }
    }
    return false;
}

bool IsValidIpv4OrEmpty(std::string_view addr) noexcept {
    if (addr.empty()) {
        return true;
    }
    int dots = 0;
    std::size_t start = 0;
    while (start <= addr.size()) {
        const std::size_t dot = addr.find('.', start);
        const std::string_view part =
            (dot == std::string_view::npos) ? addr.substr(start) : addr.substr(start, dot - start);
        if (part.empty() || part.size() > 3) {
            return false;
        }
        int oct = 0;
        for (char ch : part) {
            if (!std::isdigit(static_cast<unsigned char>(ch))) {
                return false;
            }
            oct = oct * 10 + (ch - '0');
        }
        if (oct < 0 || oct > 255) {
            return false;
        }
        if (dot == std::string_view::npos) {
            break;
        }
        ++dots;
        start = dot + 1;
    }
    return dots == 3;
}

} // namespace

std::string ControlJsonEscape(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char ch : text) {
        switch (ch) {
            case '"':  out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:
                if (ch < 0x20U) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(ch));
                    out.append(buf);
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

ControlConfigParseResult ValidateControlConfig(const ControlStreamConfig& cfg) {
    auto fail = [](std::string_view field, std::string_view msg) {
        return ControlConfigParseResult{
            .config = {},
            .error_field = std::string(field),
            .error_message = std::string(msg),
        };
    };

    if (!cfg.enable_http && !cfg.enable_tls) {
        return fail("enable_http",
                    "Turn on at least one viewer listener (HTTP or HTTPS) so your TV or browser can connect.");
    }
    if (cfg.enable_http && cfg.enable_tls && cfg.http_port != 0 && cfg.https_port != 0 &&
        cfg.http_port == cfg.https_port) {
        return fail("https_port",
                    "HTTP and HTTPS ports must be different (for example, 8080 and 8443).");
    }
    if (cfg.rtc_port_begin == 0 || cfg.rtc_port_end == 0) {
        return fail("rtc_port_begin",
                    "WebRTC UDP port range must use ports between 1 and 65535.");
    }
    if (cfg.rtc_port_begin > cfg.rtc_port_end) {
        return fail("rtc_port_end",
                    "WebRTC UDP end port must be greater than or equal to the start port.");
    }
    if (!IsValidIpv4OrEmpty(cfg.bind_address)) {
        return fail("bind_address",
                    "Bind address must be a valid IPv4 address such as 0.0.0.0 or 127.0.0.1.");
    }
    if (!NormalizeProfileOption(cfg.profile).has_value()) {
        return fail("profile",
                    "H.264 profile must be one of: auto, 64002a, 4d002a, 42e02a, or 42e028.");
    }
    if (!IsValidEncoderName(cfg.encoder)) {
        return fail("encoder",
                    "Encoder must be one of: auto, nvenc, vaapi, amf, qsv, or libx264.");
    }
    if (cfg.width < 16 || cfg.width > 7680 || (cfg.width % 2) != 0) {
        return fail("width",
                    "Video width must be an even number between 16 and 7680 pixels (for example, 1920).");
    }
    if (cfg.height < 16 || cfg.height > 4320 || (cfg.height % 2) != 0) {
        return fail("height",
                    "Video height must be an even number between 16 and 4320 pixels (for example, 1080).");
    }
    if (cfg.fps < 1 || cfg.fps > 240) {
        return fail("fps", "Frame rate must be between 1 and 240 FPS.");
    }
    if (cfg.bitrate_kbps < 500 || cfg.bitrate_kbps > 100000) {
        return fail("bitrate_kbps",
                    "Bitrate must be between 500 and 100000 kbps (15000-20000 recommended for 1080p60 LAN).");
    }
    if (cfg.duration_sec > 86400U) {
        return fail("duration_sec", "Auto-stop timer must be between 0 and 86400 seconds (24 hours).");
    }
    if (!cfg.auth_token.empty()) {
        if (cfg.auth_token.size() > 128U) {
            return fail("auth_token", "Pairing token must be 128 characters or fewer.");
        }
        for (unsigned char ch : cfg.auth_token) {
            if (ch <= 0x20U || ch == 0x7FU || ch == '&' || ch == '?' || ch == '#' || ch == ' ') {
                return fail("auth_token",
                            "Pairing token cannot contain spaces, control characters, ?, &, or #.");
            }
        }
    }

    ControlStreamConfig normalized = cfg;
    normalized.profile = *NormalizeProfileOption(cfg.profile);
    if (normalized.bind_address.empty()) {
        normalized.bind_address = "0.0.0.0";
    }
    if (normalized.web_dir.empty()) {
        normalized.web_dir = "web";
    }
    return ControlConfigParseResult{.config = std::move(normalized), .error_field = {}, .error_message = {}};
}

ControlConfigParseResult ApplyControlConfigJsonPatch(const ControlStreamConfig& base,
                                                     std::string_view json_body) {
    auto fail = [](std::string_view field, std::string_view msg) {
        return ControlConfigParseResult{
            .config = {},
            .error_field = std::string(field),
            .error_message = std::string(msg),
        };
    };

    ControlStreamConfig cfg = base;
    std::size_t pos = 0;
    SkipWs(json_body, pos);
    if (pos >= json_body.size()) {
        return ValidateControlConfig(cfg);
    }
    if (json_body[pos] != '{') {
        return fail("body", "Settings payload must be a JSON object.");
    }
    ++pos;
    SkipWs(json_body, pos);
    if (pos < json_body.size() && json_body[pos] == '}') {
        ++pos;
        SkipWs(json_body, pos);
        if (pos != json_body.size()) {
            return fail("body", "Unexpected trailing characters after JSON object.");
        }
        return ValidateControlConfig(cfg);
    }

    while (pos < json_body.size()) {
        auto key = ParseJsonString(json_body, pos);
        if (!key) {
            return fail("body", "Invalid JSON key in settings request.");
        }
        SkipWs(json_body, pos);
        if (pos >= json_body.size() || json_body[pos] != ':') {
            return fail(*key, "Expected ':' after setting name.");
        }
        ++pos;

        auto read_bool = [&](bool& dst) -> bool {
            const auto v = ParseJsonBool(json_body, pos);
            if (!v) return false;
            dst = *v;
            return true;
        };
        auto read_str = [&](std::string& dst, std::size_t max_len = 512) -> bool {
            const auto v = ParseJsonString(json_body, pos);
            if (!v || v->size() > max_len) return false;
            dst = *v;
            return true;
        };
        auto read_port = [&](uint16_t& dst) -> bool {
            const auto v = ParseJsonUint(json_body, pos);
            if (!v || *v > 65535ULL) return false;
            dst = static_cast<uint16_t>(*v);
            return true;
        };
        auto read_u32 = [&](uint32_t& dst) -> bool {
            const auto v = ParseJsonUint(json_body, pos);
            if (!v || *v > (std::numeric_limits<uint32_t>::max)()) return false;
            dst = static_cast<uint32_t>(*v);
            return true;
        };

        bool ok = false;
        if (*key == "synthetic") ok = read_bool(cfg.synthetic);
        else if (*key == "enable_http") ok = read_bool(cfg.enable_http);
        else if (*key == "enable_tls") ok = read_bool(cfg.enable_tls);
        else if (*key == "lan_only") ok = read_bool(cfg.lan_only);
        else if (*key == "require_auth") ok = read_bool(cfg.require_auth);
        else if (*key == "allow_takeover") ok = read_bool(cfg.allow_takeover);
        else if (*key == "auth_token") ok = read_str(cfg.auth_token, 128);
        else if (*key == "force_shm") ok = read_bool(cfg.force_shm);
        else if (*key == "no_audio") ok = read_bool(cfg.no_audio);
        else if (*key == "bind_address") ok = read_str(cfg.bind_address, 64);
        else if (*key == "web_dir") ok = read_str(cfg.web_dir, 512);
        else if (*key == "portal_token_path") ok = read_str(cfg.portal_token_path, 512);
        else if (*key == "audio_target") ok = read_str(cfg.audio_target, 256);
        else if (*key == "display_id") ok = read_str(cfg.display_id, 256);
        else if (*key == "http_port") ok = read_port(cfg.http_port);
        else if (*key == "https_port") ok = read_port(cfg.https_port);
        else if (*key == "rtc_port_begin") ok = read_port(cfg.rtc_port_begin);
        else if (*key == "rtc_port_end") ok = read_port(cfg.rtc_port_end);
        else if (*key == "profile") ok = read_str(cfg.profile, 32);
        else if (*key == "encoder") ok = read_str(cfg.encoder, 32);
        else if (*key == "width") ok = read_u32(cfg.width);
        else if (*key == "height") ok = read_u32(cfg.height);
        else if (*key == "fps") ok = read_u32(cfg.fps);
        else if (*key == "bitrate_kbps") ok = read_u32(cfg.bitrate_kbps);
        else if (*key == "duration_sec") ok = read_u32(cfg.duration_sec);
        else if (*key == "manage_firewall") ok = read_bool(cfg.manage_firewall);
        else {
            return fail(*key, "Unknown setting '" + *key + "'. Refresh the control page and try again.");
        }

        if (!ok) {
            return fail(*key, "Invalid value type or range for '" + *key + "'.");
        }

        SkipWs(json_body, pos);
        if (pos >= json_body.size()) {
            return fail("body", "Unterminated JSON object.");
        }
        if (json_body[pos] == '}') {
            ++pos;
            SkipWs(json_body, pos);
            if (pos != json_body.size()) {
                return fail("body", "Unexpected trailing characters after JSON object.");
            }
            return ValidateControlConfig(cfg);
        }
        if (json_body[pos] != ',') {
            return fail("body", "Expected ',' or '}' in settings JSON object.");
        }
        ++pos;
    }

    return fail("body", "Unterminated JSON object.");
}

std::string SerializeControlConfigJson(const ControlStreamConfig& cfg) {
    std::ostringstream js;
    js << "{"
       << "\"synthetic\":" << (cfg.synthetic ? "true" : "false")
       << ",\"enable_http\":" << (cfg.enable_http ? "true" : "false")
       << ",\"enable_tls\":" << (cfg.enable_tls ? "true" : "false")
       << ",\"lan_only\":" << (cfg.lan_only ? "true" : "false")
       << ",\"require_auth\":" << (cfg.require_auth ? "true" : "false")
       << ",\"allow_takeover\":" << (cfg.allow_takeover ? "true" : "false")
       << ",\"auth_token\":\"" << ControlJsonEscape(cfg.auth_token) << "\""
       << ",\"force_shm\":" << (cfg.force_shm ? "true" : "false")
       << ",\"no_audio\":" << (cfg.no_audio ? "true" : "false")
       << ",\"bind_address\":\"" << ControlJsonEscape(cfg.bind_address) << "\""
       << ",\"web_dir\":\"" << ControlJsonEscape(cfg.web_dir) << "\""
       << ",\"portal_token_path\":\"" << ControlJsonEscape(cfg.portal_token_path) << "\""
       << ",\"audio_target\":\"" << ControlJsonEscape(cfg.audio_target) << "\""
       << ",\"display_id\":\"" << ControlJsonEscape(cfg.display_id) << "\""
       << ",\"http_port\":" << cfg.http_port
       << ",\"https_port\":" << cfg.https_port
       << ",\"rtc_port_begin\":" << cfg.rtc_port_begin
       << ",\"rtc_port_end\":" << cfg.rtc_port_end
       << ",\"profile\":\"" << ControlJsonEscape(cfg.profile) << "\""
       << ",\"encoder\":\"" << ControlJsonEscape(cfg.encoder) << "\""
       << ",\"width\":" << cfg.width
       << ",\"height\":" << cfg.height
       << ",\"fps\":" << cfg.fps
       << ",\"bitrate_kbps\":" << cfg.bitrate_kbps
       << ",\"duration_sec\":" << cfg.duration_sec
       << ",\"manage_firewall\":" << (cfg.manage_firewall ? "true" : "false")
       << "}";
    return js.str();
}

std::string SerializeControlStatusJson(const ControlStatusSnapshot& snap) {
    std::ostringstream js;
    js << "{"
       << "\"state\":\"" << ControlJsonEscape(snap.state) << "\""
       << ",\"last_error\":\"" << ControlJsonEscape(snap.last_error) << "\""
       << ",\"platform\":\"" << ControlJsonEscape(snap.platform) << "\""
       << ",\"mode_label\":\"" << ControlJsonEscape(snap.mode_label) << "\""
       << ",\"active_auth_token\":\"" << ControlJsonEscape(snap.active_auth_token) << "\""
       << ",\"portal_token_exists\":" << (snap.portal_token_exists ? "true" : "false")
       << ",\"portal_token_path\":\"" << ControlJsonEscape(snap.portal_token_path) << "\""
       << ",\"bound_http_port\":" << snap.bound_http_port
       << ",\"bound_https_port\":" << snap.bound_https_port
       << ",\"control_port\":" << snap.control_port
       << ",\"metrics_url\":\"" << ControlJsonEscape(snap.metrics_url) << "\""
       << ",\"http_urls\":[";
    for (std::size_t i = 0; i < snap.http_urls.size(); ++i) {
        if (i > 0) js << ',';
        js << '"' << ControlJsonEscape(snap.http_urls[i]) << '"';
    }
    js << "],\"https_urls\":[";
    for (std::size_t i = 0; i < snap.https_urls.size(); ++i) {
        if (i > 0) js << ',';
        js << '"' << ControlJsonEscape(snap.https_urls[i]) << '"';
    }
    js << "],\"features\":{"
       << "\"synthetic_mode\":" << (snap.features.synthetic_mode ? "true" : "false")
       << ",\"linux_capture\":" << (snap.features.linux_capture ? "true" : "false")
       << ",\"windows_capture\":" << (snap.features.windows_capture ? "true" : "false")
       << "},\"config\":" << SerializeControlConfigJson(snap.config)
       << ",\"telemetry\":" << (snap.telemetry_json.empty() ? "{}" : snap.telemetry_json)
       << "}";
    return js.str();
}

std::string SerializeControlDisplaysJson(std::string_view platform,
                                         std::string_view mode,
                                         bool portal_token_exists,
                                         std::string_view portal_token_path,
                                         const std::vector<ControlDisplayItem>& displays,
                                         std::string_view note) {
    std::ostringstream js;
    js << "{"
       << "\"platform\":\"" << ControlJsonEscape(platform) << "\""
       << ",\"mode\":\"" << ControlJsonEscape(mode) << "\""
       << ",\"portal_token_exists\":" << (portal_token_exists ? "true" : "false")
       << ",\"portal_token_path\":\"" << ControlJsonEscape(portal_token_path) << "\""
       << ",\"note\":\"" << ControlJsonEscape(note) << "\""
       << ",\"displays\":[";
    for (std::size_t i = 0; i < displays.size(); ++i) {
        if (i > 0) js << ',';
        const auto& d = displays[i];
        js << "{"
           << "\"id\":\"" << ControlJsonEscape(d.id) << "\""
           << ",\"friendly_name\":\"" << ControlJsonEscape(d.friendly_name) << "\""
           << ",\"width\":" << d.width
           << ",\"height\":" << d.height
           << ",\"desktop_left\":" << d.desktop_left
           << ",\"desktop_top\":" << d.desktop_top
           << ",\"is_primary\":" << (d.is_primary ? "true" : "false")
           << ",\"is_attached\":" << (d.is_attached ? "true" : "false")
           << "}";
    }
    js << "]}";
    return js.str();
}

std::string SerializeControlFirewallJson(const ControlFirewallStatus& fw) {
    std::ostringstream js;
    js << "{"
       << "\"platform\":\"" << ControlJsonEscape(fw.platform) << "\""
       << ",\"backend\":\"" << ControlJsonEscape(fw.backend) << "\""
       << ",\"available\":" << (fw.available ? "true" : "false")
       << ",\"pkexec_available\":" << (fw.pkexec_available ? "true" : "false")
       << ",\"managed_active\":" << (fw.managed_active ? "true" : "false")
       << ",\"needs_allow_non_lan\":" << (fw.needs_allow_non_lan ? "true" : "false")
       << ",\"last_error\":\"" << ControlJsonEscape(fw.last_error) << "\""
       << ",\"manual_open_cmd\":\"" << ControlJsonEscape(fw.manual_open_cmd) << "\""
       << ",\"manual_close_cmd\":\"" << ControlJsonEscape(fw.manual_close_cmd) << "\""
       << ",\"subnets\":[";
    for (std::size_t i = 0; i < fw.subnets.size(); ++i) {
        if (i > 0) js << ',';
        const auto& s = fw.subnets[i];
        js << "{"
           << "\"cidr\":\"" << ControlJsonEscape(s.cidr) << "\""
           << ",\"iface\":\"" << ControlJsonEscape(s.iface) << "\""
           << ",\"is_rfc1918\":" << (s.is_rfc1918 ? "true" : "false")
           << ",\"allowed_with_opt_in\":" << (s.allowed_with_opt_in ? "true" : "false")
           << "}";
    }
    js << "]}";
    return js.str();
}

std::string InjectCsrfToken(std::string_view html_template, std::string_view csrf_token) {
    static constexpr std::string_view kPlaceholder = "__GHOSTDMI_CSRF_TOKEN__";
    std::string out(html_template);
    std::size_t pos = 0;
    while ((pos = out.find(kPlaceholder, pos)) != std::string::npos) {
        out.replace(pos, kPlaceholder.size(), csrf_token);
        pos += csrf_token.size();
    }
    return out;
}

} // namespace ghostdmi::net
