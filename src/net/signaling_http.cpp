#include "net/signaling_http.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>

#include <openssl/rand.h>

#include "net/signaling_protocol.hpp"

namespace ghostdmi::net {
namespace {

std::string ToLowerAscii(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

std::string LoadBinaryFile(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return {};
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

std::string_view NormalizeAuthorityHostPort(std::string_view authority,
                                            std::string_view default_port) noexcept {
    if (!default_port.empty() && authority.size() > default_port.size() + 1) {
        const std::size_t colon = authority.rfind(':');
        if (colon != std::string_view::npos &&
            authority.substr(colon + 1) == default_port) {
            return authority.substr(0, colon);
        }
    }
    return authority;
}

} // namespace

std::string GeneratePairingToken() {
    std::array<unsigned char, 6> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
        const auto now = static_cast<uint64_t>(
            std::chrono::steady_clock::now().time_since_epoch().count());
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            bytes[i] = static_cast<unsigned char>((now >> (i * 8)) ^ (i * 0x5AU));
        }
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char b : bytes) {
        out.push_back(kHex[(b >> 4U) & 0x0FU]);
        out.push_back(kHex[b & 0x0FU]);
    }
    return out;
}

bool ConstantTimeTokenEquals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

std::optional<std::string_view> ExtractQueryParam(std::string_view target,
                                                  std::string_view key) noexcept {
    const std::size_t qpos = target.find('?');
    if (qpos == std::string_view::npos || key.empty()) {
        return std::nullopt;
    }
    std::string_view query = target.substr(qpos + 1);
    const std::size_t hpos = query.find('#');
    if (hpos != std::string_view::npos) {
        query = query.substr(0, hpos);
    }
    while (!query.empty()) {
        const std::size_t amp = query.find('&');
        const std::string_view pair =
            (amp == std::string_view::npos) ? query : query.substr(0, amp);
        const std::size_t eq = pair.find('=');
        if (eq != std::string_view::npos && pair.substr(0, eq) == key) {
            return pair.substr(eq + 1);
        }
        if (amp == std::string_view::npos) {
            break;
        }
        query.remove_prefix(amp + 1);
    }
    return std::nullopt;
}

bool IsAllowedWebSocketOrigin(std::string_view origin_header,
                              std::string_view host_header) noexcept {
    if (origin_header.empty()) {
        // Non-browser clients (CLI/C++ tests) typically omit Origin.
        return true;
    }
    if (host_header.empty()) {
        return false;
    }

    const std::string origin_lower = ToLowerAscii(origin_header);
    if (origin_lower == "null") {
        return false;
    }

    std::string_view rest = origin_lower;
    std::string_view default_port;
    if (rest.rfind("http://", 0) == 0) {
        rest.remove_prefix(7);
        default_port = "80";
    } else if (rest.rfind("https://", 0) == 0) {
        rest.remove_prefix(8);
        default_port = "443";
    } else {
        return false;
    }

    const std::size_t slash = rest.find('/');
    if (slash != std::string_view::npos) {
        rest = rest.substr(0, slash);
    }
    if (rest.empty()) {
        return false;
    }

    const std::string host_lower = ToLowerAscii(host_header);
    const std::string_view norm_origin = NormalizeAuthorityHostPort(rest, default_port);
    const std::string_view norm_host = NormalizeAuthorityHostPort(host_lower, default_port);
    return norm_origin == norm_host;
}

bool IsAuthorizedTokenRequest(const HttpRequestHead& head,
                              std::string_view expected_token) noexcept {
    if (expected_token.empty()) {
        return true;
    }
    if (const auto qp = ExtractQueryParam(head.target, "token")) {
        if (ConstantTimeTokenEquals(*qp, expected_token)) {
            return true;
        }
    }
    if (const auto hdr = head.GetHeader("x-ghostdmi-token")) {
        if (ConstantTimeTokenEquals(*hdr, expected_token)) {
            return true;
        }
    }
    if (const auto auth = head.GetHeader("authorization")) {
        if (auth->size() > 7 && ToLowerAscii(auth->substr(0, 7)) == "bearer ") {
            if (ConstantTimeTokenEquals(auth->substr(7), expected_token)) {
                return true;
            }
        }
    }
    return false;
}

void HandleSignalingHttpRequest(SignalingClientConn& conn,
                                const HttpRequestHead& head,
                                const SignalingHttpContext& ctx) {
    if (head.path == "/health") {
        std::ostringstream js;
        js << R"({"ok":true,"active_session":)" << (ctx.active_session ? "true" : "false")
           << R"(,"lan_only":)" << (ctx.lan_only ? "true" : "false")
           << R"(,"tls":)" << (ctx.enable_tls ? "true" : "false")
           << R"(,"auth_required":)" << (ctx.require_auth ? "true" : "false")
           << R"(,"default_profile":")" << JsonEscape(ctx.default_profile) << R"("})";
        const std::string resp =
            FormatHttpResponse(200, "OK", "application/json; charset=utf-8", js.str());
        (void)conn.WriteAll(resp.data(), resp.size());
        return;
    }

    if (head.path == "/metrics") {
        if (ctx.require_auth && !conn.is_loopback() &&
            !IsAuthorizedTokenRequest(head, ctx.auth_token)) {
            const std::string resp = FormatHttpResponse(
                401, "Unauthorized", "application/json; charset=utf-8",
                R"({"error":"Pairing token required to read /metrics over LAN"})");
            (void)conn.WriteAll(resp.data(), resp.size());
            return;
        }
        const core::TelemetrySnapshot snap = (ctx.telemetry != nullptr)
                                                 ? ctx.telemetry->Snapshot()
                                                 : core::TelemetrySnapshot{};
        const std::string body = core::SerializeTelemetryJson(snap);
        const std::string resp =
            FormatHttpResponse(200, "OK", "application/json; charset=utf-8", body);
        (void)conn.WriteAll(resp.data(), resp.size());
        return;
    }

    const auto asset = ResolveStaticAssetPath(ctx.web_dir, head.target);
    if (!asset) {
        const std::string resp = FormatHttpResponse(404, "Not Found", "text/plain", "Not Found");
        (void)conn.WriteAll(resp.data(), resp.size());
        return;
    }

    const std::string body = LoadBinaryFile(*asset);
    const std::string_view mime = MimeTypeForExtension(asset->string());
    const std::string resp = FormatHttpResponse(200, "OK", mime, body);
    (void)conn.WriteAll(resp.data(), resp.size());
}

} // namespace ghostdmi::net
