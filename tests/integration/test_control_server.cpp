#include <gtest/gtest.h>

#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
static int CloseSock(SOCKET s) { return closesocket(s); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
static constexpr SOCKET INVALID_SOCKET = -1;
static int CloseSock(int s) { return ::close(s); }
#endif

#include "net/control_server.hpp"

namespace ghostdmi::net {
namespace {

std::string RawHttpRequest(uint16_t port, const std::string& req) {
    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        return {};
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        CloseSock(s);
        return {};
    }
    ::send(s, req.data(), req.size(), 0);
    std::string out;
    char buf[2048];
    while (true) {
        const auto n = ::recv(s, buf, sizeof(buf), 0);
        if (n <= 0) break;
        out.append(buf, static_cast<std::size_t>(n));
    }
    CloseSock(s);
    return out;
}

} // namespace

TEST(ControlServerIntegrationTest, EnforcesCsrfAndHandlesStartStopLifecycle) {
    const auto tmp_dir = std::filesystem::temp_directory_path() / "ghostdmi_ctrl_test_web";
    std::filesystem::create_directories(tmp_dir);
    {
        std::ofstream fh(tmp_dir / "control.html");
        fh << "<!doctype html><meta name=\"ghostdmi-csrf\" content=\"__GHOSTDMI_CSRF_TOKEN__\">";
    }

    std::atomic<bool> running_state{false};
    ControlStreamConfig saved{};

    ControlServerCallbacks cbs;
    cbs.get_status = [&]() {
        ControlStatusSnapshot s;
        s.state = running_state.load() ? "waiting_for_viewer" : "stopped";
        s.platform = "linux";
        s.config = saved;
        return s;
    };
    cbs.get_displays = []() {
        ControlDisplaysResponse r;
        r.platform = "windows";
        r.mode = "dxgi";
        r.displays.push_back(ControlDisplayItem{
            .id = R"(\\.\DISPLAY1)",
            .friendly_name = R"(\\.\DISPLAY1)",
            .width = 1920,
            .height = 1080,
            .is_primary = true,
            .is_attached = true,
        });
        return r;
    };
    cbs.on_start = [&](const ControlStreamConfig& cfg) {
        saved = cfg;
        running_state.store(true);
        return ControlActionResult{true, 202, "", "Starting"};
    };
    cbs.on_stop = [&]() {
        running_state.store(false);
        return ControlActionResult{true, 200, "", "Stopped"};
    };

    ControlServerConfig srv_cfg;
    srv_cfg.port = 0;
    srv_cfg.web_dir = tmp_dir;

    ControlServer srv(srv_cfg, std::move(cbs));
    ASSERT_TRUE(srv.Start()) << srv.last_error();
    const uint16_t port = srv.bound_port();
    ASSERT_GT(port, 0);

    // HTML injects CSRF token and sets CSP / X-Frame-Options.
    const std::string html_resp =
        RawHttpRequest(port, "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    EXPECT_NE(html_resp.find("200 OK"), std::string::npos);
    EXPECT_NE(html_resp.find(srv.csrf_token()), std::string::npos);
    EXPECT_NE(html_resp.find("X-Frame-Options: DENY"), std::string::npos);
    EXPECT_NE(html_resp.find("Content-Security-Policy:"), std::string::npos);

    // Displays endpoint returns DXGI descriptor.
    const std::string disp_resp =
        RawHttpRequest(port, "GET /api/displays HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    EXPECT_NE(disp_resp.find("200 OK"), std::string::npos);
    EXPECT_NE(disp_resp.find(R"(\\\\.\\DISPLAY1)"), std::string::npos);

    // POST without CSRF token is rejected (403 Forbidden).
    const std::string body = R"({"synthetic":true,"bitrate_kbps":15000})";
    const std::string no_tok_resp = RawHttpRequest(
        port,
        "POST /api/start HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
    EXPECT_NE(no_tok_resp.find("403 Forbidden"), std::string::npos);
    EXPECT_FALSE(running_state.load());

    // POST with valid CSRF token starts streaming cleanly.
    const std::string start_resp = RawHttpRequest(
        port,
        "POST /api/start HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
        "X-GHostDMI-Token: " + srv.csrf_token() + "\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
    EXPECT_NE(start_resp.find("202 Accepted"), std::string::npos);
    EXPECT_TRUE(running_state.load());
    EXPECT_EQ(saved.bitrate_kbps, 15000U);

    // Stop works cleanly with token.
    const std::string stop_resp = RawHttpRequest(
        port,
        "POST /api/stop HTTP/1.1\r\nHost: 127.0.0.1\r\n"
        "X-GHostDMI-Token: " + srv.csrf_token() + "\r\n"
        "Content-Length: 2\r\n\r\n{}");
    EXPECT_NE(stop_resp.find("200 OK"), std::string::npos);
    EXPECT_FALSE(running_state.load());

    srv.Stop();
    std::filesystem::remove_all(tmp_dir);
}

} // namespace ghostdmi::net
