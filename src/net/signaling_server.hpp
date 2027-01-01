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

#include "core/audio_types.hpp"
#include "core/network_config.hpp"
#include "core/telemetry.hpp"
#include "core/video_types.hpp"
#include "net/tls_cert.hpp"

namespace ghostdmi::net {

struct SignalingServerConfig {
    core::NetworkConfig network{};
    std::filesystem::path web_dir = "web";
    std::string bind_address = "0.0.0.0";
    std::string default_profile = "auto";
    uint32_t video_bitrate_kbps = 18000;
    bool enable_http = true;
    bool enable_tls = true;
    bool allow_port_fallback = false; // If requested port is busy, bind next free port
    bool require_auth = true;         // Require pairing token for /ws (and non-loopback /metrics)
    std::string auth_token;           // Optional fixed token; auto-generated if empty & require_auth
    bool allow_takeover = false;      // If false, reject a second viewer while one is connected
    core::TelemetryRegistry* telemetry = nullptr; // Optional non-owning telemetry source
};

struct SignalingServerCallbacks {
    std::function<void(const std::string& profile_level_id, int payload_type)> on_session_connected;
    std::function<void()> on_session_disconnected;
    std::function<void()> on_keyframe_requested;
    std::function<void(double rtt_ms, double packet_loss_pct)> on_rtcp_stats;
};

struct SignalingServerStats {
    uint64_t rejected_non_lan_peers = 0;
    uint64_t rejected_origin_requests = 0;
    uint64_t rejected_unauthorized_peers = 0;
    uint64_t rejected_takeover_attempts = 0;
    uint64_t malformed_messages = 0;
    uint64_t sessions_started = 0;
    uint64_t sessions_closed = 0;
    uint64_t keyframe_requests = 0;
};

/// Platform-agnostic embedded HTTP/HTTPS + RFC 6455 WebSocket signaling server.
///
/// - Enforces `core::IsAllowedPeerIpv4()` on accept when `network.lan_only == true`.
/// - Enforces WebSocket `Origin` == `Host` (blocks cross-site WebSocket hijacking).
/// - Requires a pairing token on `/ws` (and non-loopback `/metrics`) when `require_auth == true`.
/// - Rejects concurrent session hijacking unless `allow_takeover == true`.
/// - Never invokes `sudo` or modifies host firewall rules.
class SignalingServer {
public:
    SignalingServer(SignalingServerConfig config, SignalingServerCallbacks callbacks = {});
    ~SignalingServer();

    SignalingServer(const SignalingServer&) = delete;
    SignalingServer& operator=(const SignalingServer&) = delete;

    [[nodiscard]] bool Start();
    void Stop();

    [[nodiscard]] bool SendVideoPacket(const core::EncodedPacket& pkt);
    [[nodiscard]] bool SendAudioPacket(const core::EncodedAudioPacket& pkt);
    void InjectRtcpStats(double rtt_ms, double packet_loss_pct);

    [[nodiscard]] bool is_running() const noexcept {
        return running_.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool has_active_session() const noexcept;
    [[nodiscard]] uint16_t bound_http_port() const noexcept {
        return bound_http_port_.load(std::memory_order_acquire);
    }
    [[nodiscard]] uint16_t bound_https_port() const noexcept {
        return bound_https_port_.load(std::memory_order_acquire);
    }
    [[nodiscard]] const std::string& auth_token() const noexcept { return auth_token_; }
    [[nodiscard]] bool auth_required() const noexcept { return config_.require_auth; }
    [[nodiscard]] const std::vector<std::string>& lan_ips() const noexcept { return lan_ips_; }
    [[nodiscard]] SignalingServerStats Stats() const noexcept;
    [[nodiscard]] const std::string& last_error() const noexcept { return last_error_; }

private:
    struct ActiveSession;

    void AcceptLoop(std::uintptr_t listen_sock, bool is_tls);
    void HandleClient(std::shared_ptr<class SignalingClientConn> conn);
    void HandleWebSocket(std::shared_ptr<class SignalingClientConn> conn);

    [[nodiscard]] bool TryInstallSession(std::shared_ptr<ActiveSession> new_session,
                                         const SignalingClientConn* caller);
    void ReplaceSession(std::shared_ptr<ActiveSession> new_session);
    void ClearSession(const ActiveSession* expected_session);
    void PruneFinishedWorkers();

    SignalingServerConfig config_;
    SignalingServerCallbacks callbacks_;
    std::string auth_token_;
    std::vector<std::string> lan_ips_;
    TlsContextPtr tls_ctx_;
    std::string last_error_;

    std::atomic<bool> running_{false};
    std::atomic<uint16_t> bound_http_port_{0};
    std::atomic<uint16_t> bound_https_port_{0};
    std::uintptr_t http_listen_sock_{~static_cast<std::uintptr_t>(0)};
    std::uintptr_t https_listen_sock_{~static_cast<std::uintptr_t>(0)};

    std::thread http_accept_thread_;
    std::thread https_accept_thread_;

    mutable std::mutex session_mutex_;
    std::shared_ptr<ActiveSession> active_session_;

    std::mutex clients_mutex_;
    std::vector<std::shared_ptr<class SignalingClientConn>> active_clients_;

    struct WorkerEntry {
        std::shared_ptr<std::atomic<bool>> done;
        std::thread thread;
    };
    std::mutex workers_mutex_;
    std::vector<WorkerEntry> workers_;

    std::atomic<uint64_t> rejected_non_lan_peers_{0};
    std::atomic<uint64_t> rejected_origin_requests_{0};
    std::atomic<uint64_t> rejected_unauthorized_peers_{0};
    std::atomic<uint64_t> rejected_takeover_attempts_{0};
    std::atomic<uint64_t> malformed_messages_{0};
    std::atomic<uint64_t> sessions_started_{0};
    std::atomic<uint64_t> sessions_closed_{0};
    std::atomic<uint64_t> keyframe_requests_{0};
};

} // namespace ghostdmi::net
