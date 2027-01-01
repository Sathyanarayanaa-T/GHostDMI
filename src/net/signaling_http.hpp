#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "core/telemetry.hpp"
#include "net/http_static.hpp"
#include "net/signaling_socket.hpp"

namespace ghostdmi::net {

struct SignalingHttpContext {
    std::filesystem::path web_dir;
    bool lan_only = true;
    bool enable_tls = true;
    bool require_auth = true;
    std::string auth_token;
    std::string default_profile;
    bool active_session = false;
    core::TelemetryRegistry* telemetry = nullptr;
};

/// Generates a cryptographically random 12-hex-char pairing token (48 bits).
[[nodiscard]] std::string GeneratePairingToken();

/// Constant-time string comparison for token checks.
[[nodiscard]] bool ConstantTimeTokenEquals(std::string_view a, std::string_view b) noexcept;

/// Extracts a raw query parameter value from a request target (e.g. `/ws?token=abc` -> `abc`).
[[nodiscard]] std::optional<std::string_view> ExtractQueryParam(std::string_view target,
                                                                std::string_view key) noexcept;

/// Validates WebSocket `Origin` header against the request `Host` header to block CSWSH.
/// - Missing `Origin` is allowed (non-browser clients/tests).
/// - `Origin: null`, malformed URLs, or mismatched host/port are rejected.
[[nodiscard]] bool IsAllowedWebSocketOrigin(std::string_view origin_header,
                                            std::string_view host_header) noexcept;

/// Checks pairing token from `?token=`, `Authorization: Bearer <tok>`, or `X-GHostDMI-Token`.
[[nodiscard]] bool IsAuthorizedTokenRequest(const HttpRequestHead& head,
                                            std::string_view expected_token) noexcept;

/// Dispatches non-WebSocket HTTP GET requests (`/health`, `/metrics`, static viewer assets).
void HandleSignalingHttpRequest(SignalingClientConn& conn,
                                const HttpRequestHead& head,
                                const SignalingHttpContext& ctx);

} // namespace ghostdmi::net
