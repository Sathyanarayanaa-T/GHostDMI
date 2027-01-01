#include "net/control_server.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>

#include <openssl/rand.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using CtrlSocketHandle = SOCKET;
constexpr CtrlSocketHandle kCtrlInvalidSocket = INVALID_SOCKET;
inline int CtrlCloseSocket(CtrlSocketHandle s) { return closesocket(s); }
inline int CtrlShutdownSocket(CtrlSocketHandle s) { return shutdown(s, SD_BOTH); }
inline int CtrlPoll(WSAPOLLFD* fds, unsigned long nfds, int timeout_ms) {
    return WSAPoll(fds, nfds, timeout_ms);
}
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using CtrlSocketHandle = int;
constexpr CtrlSocketHandle kCtrlInvalidSocket = -1;
inline int CtrlCloseSocket(CtrlSocketHandle s) { return ::close(s); }
inline int CtrlShutdownSocket(CtrlSocketHandle s) { return ::shutdown(s, SHUT_RDWR); }
inline int CtrlPoll(pollfd* fds, nfds_t nfds, int timeout_ms) {
    return ::poll(fds, nfds, timeout_ms);
}
#endif

#include "net/http_static.hpp"

namespace ghostdmi::net {
namespace {

constexpr std::size_t kMaxCtrlHeaderBytes = 16384;
constexpr std::size_t kMaxCtrlBodyBytes = 16384;
constexpr int kCtrlPollTimeoutMs = 100;

#ifdef _WIN32
struct CtrlWinsockGuard {
    CtrlWinsockGuard() {
        WSADATA wsa{};
        ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }
    ~CtrlWinsockGuard() {
        if (ok) WSACleanup();
    }
    bool ok = false;
};
void EnsureCtrlWinsock() {
    static CtrlWinsockGuard guard;
}
#else
void EnsureCtrlWinsock() {}
#endif

std::uintptr_t ToHandleVal(CtrlSocketHandle s) noexcept {
    return static_cast<std::uintptr_t>(s);
}
CtrlSocketHandle FromHandleVal(std::uintptr_t v) noexcept {
    return static_cast<CtrlSocketHandle>(v);
}

std::string GenerateCsrfToken() {
    std::array<unsigned char, 24> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
        // Fallback entropy if OpenSSL RAND fails (should not happen in practice).
        const auto now = static_cast<uint64_t>(
            std::chrono::steady_clock::now().time_since_epoch().count());
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            bytes[i] = static_cast<unsigned char>((now >> ((i % 8) * 8)) ^ (i * 0x5AU));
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

bool ConstantTimeEqual(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

std::string LoadFileText(const std::filesystem::path& path) {
    std::ifstream fh(path, std::ios::binary);
    if (!fh) {
        return {};
    }
    std::ostringstream ss;
    ss << fh.rdbuf();
    return ss.str();
}

void SendAll(CtrlSocketHandle s, std::string_view data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
#ifdef _WIN32
        const int n = ::send(s, data.data() + sent,
                             static_cast<int>(std::min<std::size_t>(data.size() - sent, 65536)), 0);
#else
        const ssize_t n = ::send(s, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
#endif
        if (n <= 0) {
            break;
        }
        sent += static_cast<std::size_t>(n);
    }
}

std::string FormatCtrlResponse(int status_code,
                               std::string_view reason,
                               std::string_view content_type,
                               std::string_view body,
                               bool include_csp = false) {
    std::ostringstream out;
    out << "HTTP/1.1 " << status_code << ' ' << reason << "\r\n"
        << "Content-Type: " << content_type << "\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Cache-Control: no-store\r\n"
        << "X-Content-Type-Options: nosniff\r\n"
        << "X-Frame-Options: DENY\r\n"
        << "Referrer-Policy: no-referrer\r\n";
    if (include_csp) {
        out << "Content-Security-Policy: default-src 'self'; img-src 'self' data:; "
               "style-src 'self'; script-src 'self'; connect-src 'self'; "
               "frame-ancestors 'none'; base-uri 'self'\r\n";
    }
    out << "Connection: close\r\n\r\n";
    std::string resp = out.str();
    resp.append(body);
    return resp;
}

std::string FormatActionJson(const ControlActionResult& res) {
    std::ostringstream js;
    js << "{\"ok\":" << (res.ok ? "true" : "false")
       << ",\"error_field\":\"" << ControlJsonEscape(res.error_field) << "\""
       << ",\"message\":\"" << ControlJsonEscape(res.message) << "\"}";
    return js.str();
}

CtrlSocketHandle BindLoopbackSocket(uint16_t port, uint16_t& bound_port_out) {
    CtrlSocketHandle s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == kCtrlInvalidSocket) {
        return kCtrlInvalidSocket;
    }

#ifdef _WIN32
    BOOL excl = TRUE;
    ::setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                 reinterpret_cast<const char*>(&excl), sizeof(excl));
#else
    int reuse = 1;
    ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        CtrlCloseSocket(s);
        return kCtrlInvalidSocket;
    }
    if (::listen(s, 16) != 0) {
        CtrlCloseSocket(s);
        return kCtrlInvalidSocket;
    }

    sockaddr_in actual{};
#ifdef _WIN32
    int alen = sizeof(actual);
#else
    socklen_t alen = sizeof(actual);
#endif
    if (::getsockname(s, reinterpret_cast<sockaddr*>(&actual), &alen) != 0) {
        CtrlCloseSocket(s);
        return kCtrlInvalidSocket;
    }
    bound_port_out = ntohs(actual.sin_port);
    return s;
}

CtrlSocketHandle BindLoopbackWithFallback(uint16_t requested, bool allow_fallback, uint16_t& out_port) {
    CtrlSocketHandle s = BindLoopbackSocket(requested, out_port);
    if (s != kCtrlInvalidSocket || !allow_fallback || requested == 0) {
        return s;
    }
    for (uint16_t offset = 1; offset <= 32; ++offset) {
        if (requested > static_cast<uint16_t>(65535U - offset)) {
            break;
        }
        s = BindLoopbackSocket(static_cast<uint16_t>(requested + offset), out_port);
        if (s != kCtrlInvalidSocket) {
            return s;
        }
    }
    return BindLoopbackSocket(0, out_port);
}

std::string ParsePortalTokenOverrideJson(std::string_view body) {
    if (body.empty()) {
        return {};
    }
    const std::string_view key = "\"portal_token_path\"";
    const std::size_t kpos = body.find(key);
    if (kpos == std::string_view::npos) {
        return {};
    }
    std::size_t pos = body.find(':', kpos + key.size());
    if (pos == std::string_view::npos) {
        return {};
    }
    ++pos;
    while (pos < body.size() && std::isspace(static_cast<unsigned char>(body[pos]))) {
        ++pos;
    }
    if (pos >= body.size() || body[pos] != '"') {
        return {};
    }
    ++pos;
    std::string out;
    while (pos < body.size() && body[pos] != '"') {
        if (body[pos] == '\\' && pos + 1 < body.size()) {
            ++pos;
        }
        out.push_back(body[pos++]);
    }
    return out;
}

} // namespace

ControlServer::ControlServer(ControlServerConfig config, ControlServerCallbacks callbacks)
    : config_(std::move(config)),
      callbacks_(std::move(callbacks)),
      csrf_token_(GenerateCsrfToken()) {
    EnsureCtrlWinsock();
}

ControlServer::~ControlServer() {
    Stop();
}

std::string ControlServer::url() const {
    const uint16_t p = bound_port_.load(std::memory_order_acquire);
    if (p == 0) {
        return {};
    }
    return "http://127.0.0.1:" + std::to_string(p) + "/";
}

bool ControlServer::Start() {
    if (running_.load(std::memory_order_acquire)) {
        return false;
    }
    EnsureCtrlWinsock();
    uint16_t bound = 0;
    CtrlSocketHandle s = BindLoopbackWithFallback(config_.port, config_.allow_port_fallback, bound);
    if (s == kCtrlInvalidSocket) {
        last_error_ = "failed to bind loopback control UI port " + std::to_string(config_.port);
        return false;
    }
    listen_sock_ = ToHandleVal(s);
    bound_port_.store(bound, std::memory_order_release);
    running_.store(true, std::memory_order_release);
    accept_thread_ = std::thread([this]() { AcceptLoop(); });
    return true;
}

void ControlServer::Stop() {
    if (!running_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    const CtrlSocketHandle ls = FromHandleVal(listen_sock_);
    listen_sock_ = ToHandleVal(kCtrlInvalidSocket);
    if (ls != kCtrlInvalidSocket) {
        CtrlShutdownSocket(ls);
        CtrlCloseSocket(ls);
    }
    if (accept_thread_.joinable()) {
        accept_thread_.join();
    }
    std::vector<WorkerEntry> to_join;
    {
        std::lock_guard<std::mutex> lock(workers_mutex_);
        to_join = std::move(workers_);
    }
    for (auto& w : to_join) {
        if (w.thread.joinable()) {
            w.thread.join();
        }
    }
    bound_port_.store(0, std::memory_order_release);
}

void ControlServer::PruneFinishedWorkers() {
    std::lock_guard<std::mutex> lock(workers_mutex_);
    auto it = workers_.begin();
    while (it != workers_.end()) {
        if (it->done->load(std::memory_order_acquire)) {
            if (it->thread.joinable()) {
                it->thread.join();
            }
            it = workers_.erase(it);
        } else {
            ++it;
        }
    }
}

void ControlServer::AcceptLoop() {
    const CtrlSocketHandle ls = FromHandleVal(listen_sock_);
    while (running_.load(std::memory_order_acquire)) {
#ifdef _WIN32
        WSAPOLLFD pfd{};
        pfd.fd = ls;
        pfd.events = POLLIN;
#else
        pollfd pfd{};
        pfd.fd = ls;
        pfd.events = POLLIN;
#endif
        if (CtrlPoll(&pfd, 1, kCtrlPollTimeoutMs) <= 0) {
            continue;
        }
        sockaddr_in peer{};
#ifdef _WIN32
        int plen = sizeof(peer);
#else
        socklen_t plen = sizeof(peer);
#endif
        CtrlSocketHandle cs = ::accept(ls, reinterpret_cast<sockaddr*>(&peer), &plen);
        if (cs == kCtrlInvalidSocket) {
            continue;
        }
        char ip_buf[INET_ADDRSTRLEN]{};
        const char* ip_ptr = inet_ntop(AF_INET, &peer.sin_addr, ip_buf, sizeof(ip_buf));
        if (ip_ptr == nullptr || std::string_view(ip_ptr) != "127.0.0.1") {
            CtrlCloseSocket(cs);
            continue;
        }
        int nodelay = 1;
#ifdef _WIN32
        ::setsockopt(cs, IPPROTO_TCP, TCP_NODELAY,
                     reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
#else
        ::setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
#endif
        PruneFinishedWorkers();
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::lock_guard<std::mutex> lock(workers_mutex_);
        workers_.push_back(WorkerEntry{
            .done = done,
            .thread = std::thread([this, cs, done]() {
                HandleClient(ToHandleVal(cs));
                CtrlCloseSocket(cs);
                done->store(true, std::memory_order_release);
            }),
        });
    }
}

void ControlServer::HandleClient(std::uintptr_t client_sock_val) {
    const CtrlSocketHandle cs = FromHandleVal(client_sock_val);
    std::string req;
    req.reserve(2048);
    char buf[2048];

    std::size_t hdr_end = std::string::npos;
    while (hdr_end == std::string::npos && req.size() < kMaxCtrlHeaderBytes) {
        if (!running_.load(std::memory_order_acquire)) {
            return;
        }
#ifdef _WIN32
        WSAPOLLFD pfd{};
        pfd.fd = cs;
        pfd.events = POLLIN;
#else
        pollfd pfd{};
        pfd.fd = cs;
        pfd.events = POLLIN;
#endif
        if (CtrlPoll(&pfd, 1, 2000) <= 0) {
            return;
        }
        const int n = static_cast<int>(::recv(cs, buf, sizeof(buf), 0));
        if (n <= 0) {
            return;
        }
        req.append(buf, static_cast<std::size_t>(n));
        hdr_end = req.find("\r\n\r\n");
    }

    if (hdr_end == std::string::npos) {
        SendAll(cs, FormatCtrlResponse(400, "Bad Request", "text/plain", "Bad Request"));
        return;
    }

    const auto head = ParseHttpRequestHead(req.substr(0, hdr_end + 2));
    if (!head) {
        SendAll(cs, FormatCtrlResponse(400, "Bad Request", "text/plain", "Bad Request"));
        return;
    }

    std::size_t content_length = 0;
    if (const auto cl = head->GetHeader("content-length")) {
        for (char ch : *cl) {
            if (!std::isdigit(static_cast<unsigned char>(ch))) {
                SendAll(cs, FormatCtrlResponse(400, "Bad Request", "text/plain", "Invalid Content-Length"));
                return;
            }
            content_length = content_length * 10 + static_cast<std::size_t>(ch - '0');
            if (content_length > kMaxCtrlBodyBytes) {
                SendAll(cs, FormatCtrlResponse(413, "Payload Too Large", "text/plain", "Payload too large"));
                return;
            }
        }
    }

    std::string body = req.substr(hdr_end + 4);
    while (body.size() < content_length) {
        if (!running_.load(std::memory_order_acquire)) {
            return;
        }
#ifdef _WIN32
        WSAPOLLFD pfd{};
        pfd.fd = cs;
        pfd.events = POLLIN;
#else
        pollfd pfd{};
        pfd.fd = cs;
        pfd.events = POLLIN;
#endif
        if (CtrlPoll(&pfd, 1, 2000) <= 0) {
            return;
        }
        const std::size_t rem = content_length - body.size();
        const int n = static_cast<int>(::recv(cs, buf,
                                              static_cast<int>(std::min<std::size_t>(rem, sizeof(buf))), 0));
        if (n <= 0) {
            return;
        }
        body.append(buf, static_cast<std::size_t>(n));
    }
    if (body.size() > content_length) {
        body.resize(content_length);
    }

    const std::string token_hdr(
        head->GetHeader("x-ghostdmi-token").value_or(std::string_view{}));
    HandleRoute(client_sock_val, head->method, head->target, head->path, body, token_hdr);
}

void ControlServer::HandleRoute(std::uintptr_t client_sock_val,
                                const std::string& method,
                                const std::string& target,
                                const std::string& path,
                                const std::string& body,
                                const std::string& token_header) {
    const CtrlSocketHandle cs = FromHandleVal(client_sock_val);

    if (method == "GET") {
        if (path == "/" || path == "/control" || path == "/control.html") {
            const auto asset = ResolveStaticAssetPath(config_.web_dir, "/control.html");
            if (!asset) {
                SendAll(cs, FormatCtrlResponse(404, "Not Found", "text/plain",
                                               "Control UI assets (control.html) not found in web_dir."));
                return;
            }
            const std::string raw_html = LoadFileText(*asset);
            const std::string html = InjectCsrfToken(raw_html, csrf_token_);
            SendAll(cs, FormatCtrlResponse(200, "OK", "text/html; charset=utf-8", html, true));
            return;
        }

        if (path == "/api/status") {
            ControlStatusSnapshot snap = callbacks_.get_status
                                             ? callbacks_.get_status()
                                             : ControlStatusSnapshot{};
            snap.control_port = bound_port_.load(std::memory_order_acquire);
            SendAll(cs, FormatCtrlResponse(200, "OK", "application/json; charset=utf-8",
                                           SerializeControlStatusJson(snap)));
            return;
        }

        if (path == "/api/displays") {
            ControlDisplaysResponse resp = callbacks_.get_displays
                                               ? callbacks_.get_displays()
                                               : ControlDisplaysResponse{};
            const std::string js = SerializeControlDisplaysJson(resp.platform,
                                                                resp.mode,
                                                                resp.portal_token_exists,
                                                                resp.portal_token_path,
                                                                resp.displays,
                                                                resp.note);
            SendAll(cs, FormatCtrlResponse(200, "OK", "application/json; charset=utf-8", js));
            return;
        }

        if (path == "/api/firewall") {
            const ControlFirewallStatus fw = callbacks_.get_firewall
                                                 ? callbacks_.get_firewall()
                                                 : ControlFirewallStatus{};
            SendAll(cs, FormatCtrlResponse(200, "OK", "application/json; charset=utf-8",
                                           SerializeControlFirewallJson(fw)));
            return;
        }

        const auto asset = ResolveStaticAssetPath(config_.web_dir, target);
        if (!asset) {
            SendAll(cs, FormatCtrlResponse(404, "Not Found", "text/plain", "Not Found"));
            return;
        }
        const std::string file_body = LoadFileText(*asset);
        SendAll(cs, FormatCtrlResponse(200, "OK", MimeTypeForExtension(asset->string()), file_body));
        return;
    }

    if (method == "POST") {
        if (!ConstantTimeEqual(token_header, csrf_token_)) {
            const ControlActionResult denied{
                .ok = false,
                .http_status = 403,
                .error_field = "auth",
                .message = "Missing or invalid local control token. Reload this page and try again.",
            };
            SendAll(cs, FormatCtrlResponse(403, "Forbidden", "application/json; charset=utf-8",
                                           FormatActionJson(denied)));
            return;
        }

        const ControlStatusSnapshot snap = callbacks_.get_status
                                               ? callbacks_.get_status()
                                               : ControlStatusSnapshot{};

        if (path == "/api/start" || path == "/api/config") {
            const auto parsed = ApplyControlConfigJsonPatch(snap.config, body);
            if (!parsed.ok()) {
                const ControlActionResult bad{
                    .ok = false,
                    .http_status = 400,
                    .error_field = parsed.error_field,
                    .message = parsed.error_message,
                };
                SendAll(cs, FormatCtrlResponse(400, "Bad Request", "application/json; charset=utf-8",
                                               FormatActionJson(bad)));
                return;
            }
            const ControlActionResult res = (path == "/api/start")
                                                ? (callbacks_.on_start
                                                       ? callbacks_.on_start(parsed.config)
                                                       : ControlActionResult{false, 501, "", "Start handler unavailable."})
                                                : (callbacks_.on_save_config
                                                       ? callbacks_.on_save_config(parsed.config)
                                                       : ControlActionResult{true, 200, "", "Settings saved."});
            const int code = res.http_status > 0 ? res.http_status : (res.ok ? 200 : 400);
            const char* reason = (code == 200) ? "OK"
                                 : (code == 202) ? "Accepted"
                                 : (code == 400) ? "Bad Request"
                                 : (code == 409) ? "Conflict"
                                 : "Internal Server Error";
            SendAll(cs, FormatCtrlResponse(code, reason, "application/json; charset=utf-8",
                                           FormatActionJson(res)));
            return;
        }

        if (path == "/api/stop") {
            const ControlActionResult res = callbacks_.on_stop
                                                ? callbacks_.on_stop()
                                                : ControlActionResult{true, 200, "", "Stopped."};
            SendAll(cs, FormatCtrlResponse(res.ok ? 200 : 500,
                                           res.ok ? "OK" : "Internal Server Error",
                                           "application/json; charset=utf-8",
                                           FormatActionJson(res)));
            return;
        }

        if (path == "/api/keyframe") {
            const ControlActionResult res = callbacks_.on_keyframe
                                                ? callbacks_.on_keyframe()
                                                : ControlActionResult{false, 409, "", "No active stream."};
            const int code = res.http_status > 0 ? res.http_status : (res.ok ? 200 : 409);
            SendAll(cs, FormatCtrlResponse(code, code == 200 ? "OK" : "Conflict",
                                           "application/json; charset=utf-8",
                                           FormatActionJson(res)));
            return;
        }

        if (path == "/api/portal/reset-token") {
            const std::string override_path = ParsePortalTokenOverrideJson(body);
            const ControlActionResult res =
                callbacks_.on_reset_portal_token
                    ? callbacks_.on_reset_portal_token(override_path)
                    : ControlActionResult{false, 404, "", "Not applicable on this platform."};
            const int code = res.http_status > 0 ? res.http_status : (res.ok ? 200 : 400);
            SendAll(cs, FormatCtrlResponse(code, code == 200 ? "OK" : "Bad Request",
                                           "application/json; charset=utf-8",
                                           FormatActionJson(res)));
            return;
        }

        if (path == "/api/firewall/open") {
            const bool allow_non_rfc1918 =
                (body.find("\"allow_non_rfc1918\":true") != std::string::npos) ||
                (body.find("\"allow_non_rfc1918\": true") != std::string::npos);
            const ControlActionResult res =
                callbacks_.on_firewall_open
                    ? callbacks_.on_firewall_open(allow_non_rfc1918)
                    : ControlActionResult{false, 404, "", "Firewall helper is not available on this platform."};
            const int code = res.http_status > 0 ? res.http_status : (res.ok ? 200 : 400);
            const char* reason = (code == 200) ? "OK" : (code == 403 ? "Forbidden" : (code == 404 ? "Not Found" : "Bad Request"));
            SendAll(cs, FormatCtrlResponse(code, reason, "application/json; charset=utf-8",
                                           FormatActionJson(res)));
            return;
        }

        if (path == "/api/firewall/close") {
            const ControlActionResult res =
                callbacks_.on_firewall_close
                    ? callbacks_.on_firewall_close()
                    : ControlActionResult{false, 404, "", "Firewall helper is not available on this platform."};
            const int code = res.http_status > 0 ? res.http_status : (res.ok ? 200 : 400);
            const char* reason = (code == 200) ? "OK" : (code == 404 ? "Not Found" : "Bad Request");
            SendAll(cs, FormatCtrlResponse(code, reason, "application/json; charset=utf-8",
                                           FormatActionJson(res)));
            return;
        }

        SendAll(cs, FormatCtrlResponse(404, "Not Found", "application/json; charset=utf-8",
                                       R"({"ok":false,"message":"Unknown control API endpoint."})"));
        return;
    }

    SendAll(cs, FormatCtrlResponse(405, "Method Not Allowed", "text/plain", "Method Not Allowed"));
}

} // namespace ghostdmi::net
