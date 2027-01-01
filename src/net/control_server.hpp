#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "net/control_protocol.hpp"

namespace ghostdmi::net {

struct ControlActionResult {
    bool ok = false;
    int http_status = 200;
    std::string error_field;
    std::string message;
};

struct ControlDisplaysResponse {
    std::string platform;
    std::string mode; // "dxgi" | "portal" | "synthetic" | "unavailable"
    bool portal_token_exists = false;
    std::string portal_token_path;
    std::string note;
    std::vector<ControlDisplayItem> displays;
};

struct ControlServerCallbacks {
    std::function<ControlStatusSnapshot()> get_status;
    std::function<ControlDisplaysResponse()> get_displays;
    std::function<ControlActionResult(const ControlStreamConfig&)> on_start;
    std::function<ControlActionResult()> on_stop;
    std::function<ControlActionResult(const ControlStreamConfig&)> on_save_config;
    std::function<ControlActionResult()> on_keyframe;
    std::function<ControlActionResult(const std::string& token_path_override)> on_reset_portal_token;
    std::function<ControlFirewallStatus()> get_firewall;
    std::function<ControlActionResult(bool allow_non_rfc1918)> on_firewall_open;
    std::function<ControlActionResult()> on_firewall_close;
};

struct ControlServerConfig {
    uint16_t port = 18080;
    bool allow_port_fallback = true;
    std::filesystem::path web_dir = "web";
};

/// Loopback-only (`127.0.0.1`) HTTP control server for the local Host Control UI.
///
/// Security invariants:
/// - Always binds strictly to `127.0.0.1` (never exposed to LAN/Wi-Fi).
/// - Every mutating `POST` endpoint requires a matching per-process CSRF token
///   in the `X-GHostDMI-Token` header (injected into `control.html` at serve time).
/// - Sets `X-Frame-Options: DENY`, `Content-Security-Policy`, and `no-store`.
class ControlServer {
public:
    ControlServer(ControlServerConfig config, ControlServerCallbacks callbacks);
    ~ControlServer();

    ControlServer(const ControlServer&) = delete;
    ControlServer& operator=(const ControlServer&) = delete;

    [[nodiscard]] bool Start();
    void Stop();

    [[nodiscard]] bool is_running() const noexcept {
        return running_.load(std::memory_order_acquire);
    }
    [[nodiscard]] uint16_t bound_port() const noexcept {
        return bound_port_.load(std::memory_order_acquire);
    }
    [[nodiscard]] const std::string& csrf_token() const noexcept { return csrf_token_; }
    [[nodiscard]] const std::string& last_error() const noexcept { return last_error_; }
    [[nodiscard]] std::string url() const;

private:
    void AcceptLoop();
    void HandleClient(std::uintptr_t client_sock_val);
    void HandleRoute(std::uintptr_t client_sock_val,
                     const std::string& method,
                     const std::string& target,
                     const std::string& path,
                     const std::string& body,
                     const std::string& token_header);
    void PruneFinishedWorkers();

    ControlServerConfig config_;
    ControlServerCallbacks callbacks_;
    std::string csrf_token_;
    std::string last_error_;

    std::atomic<bool> running_{false};
    std::atomic<uint16_t> bound_port_{0};
    std::uintptr_t listen_sock_{~static_cast<std::uintptr_t>(0)};
    std::thread accept_thread_;

    struct WorkerEntry {
        std::shared_ptr<std::atomic<bool>> done;
        std::thread thread;
    };
    std::mutex workers_mutex_;
    std::vector<WorkerEntry> workers_;
};

} // namespace ghostdmi::net
