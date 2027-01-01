#include "net/signaling_server.hpp"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <optional>
#include <sstream>
#include <utility>

#include <openssl/ssl.h>

#include "net/http_static.hpp"
#include "net/signaling_http.hpp"
#include "net/signaling_protocol.hpp"
#include "net/signaling_socket.hpp"
#include "net/webrtc_transport.hpp"

namespace ghostdmi::net {
namespace {

std::string ToLowerAscii(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

} // namespace

struct SignalingServer::ActiveSession {
    std::shared_ptr<SignalingClientConn> conn;
    SignalingStateMachine fsm;
    std::mutex fsm_mutex;
    std::shared_ptr<WebRtcTransport> transport;
    std::atomic<bool> notified_connected{false};
    std::atomic<bool> closed{false};

    ActiveSession(std::shared_ptr<SignalingClientConn> c, std::string default_profile)
        : conn(std::move(c)), fsm(std::move(default_profile)) {}

    void Close() noexcept {
        if (closed.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        if (transport) {
            transport->Close();
        }
    }
};

SignalingServer::SignalingServer(SignalingServerConfig config, SignalingServerCallbacks callbacks)
    : config_(std::move(config)), callbacks_(std::move(callbacks)) {
    EnsureSignalingWinsock();
    if (config_.require_auth) {
        auth_token_ = config_.auth_token.empty() ? GeneratePairingToken() : config_.auth_token;
    } else {
        auth_token_.clear();
    }
    lan_ips_ = DetectLanIpv4(!config_.network.lan_only);
}

SignalingServer::~SignalingServer() {
    Stop();
}

bool SignalingServer::Start() {
    if (running_.load(std::memory_order_acquire)) {
        return false;
    }

    EnsureSignalingWinsock();

    if (!config_.enable_http && !config_.enable_tls) {
        last_error_ = "both HTTP and HTTPS listeners are disabled";
        return false;
    }
    if (config_.network.rtc_port_range_begin == 0 ||
        config_.network.rtc_port_range_end == 0 ||
        config_.network.rtc_port_range_begin > config_.network.rtc_port_range_end) {
        last_error_ = "invalid WebRTC UDP port range";
        return false;
    }

    if (config_.enable_tls) {
        std::string tls_err;
        tls_ctx_ = CreateInMemorySelfSignedTlsContext(lan_ips_, tls_err);
        if (!tls_ctx_) {
            last_error_ = "failed to initialize TLS context: " + tls_err;
            return false;
        }
    }

    SignalingSocketHandle http_sock = kInvalidSignalingSocket;
    SignalingSocketHandle https_sock = kInvalidSignalingSocket;
    uint16_t http_port = 0;
    uint16_t https_port = 0;

    if (config_.enable_http) {
        http_sock = CreateSignalingListenSocketWithFallback(
            config_.bind_address,
            config_.network.http_port,
            0U,
            config_.allow_port_fallback,
            http_port);
        if (http_sock == kInvalidSignalingSocket) {
            last_error_ = "failed to bind HTTP signaling port " +
                          std::to_string(config_.network.http_port);
            tls_ctx_.reset();
            return false;
        }
    }

    if (config_.enable_tls) {
        https_sock = CreateSignalingListenSocketWithFallback(
            config_.bind_address,
            config_.network.https_port,
            http_port,
            config_.allow_port_fallback,
            https_port);
        if (https_sock == kInvalidSignalingSocket) {
            if (http_sock != kInvalidSignalingSocket) {
                CloseSignalingSocket(http_sock);
            }
            last_error_ = "failed to bind HTTPS signaling port " +
                          std::to_string(config_.network.https_port);
            tls_ctx_.reset();
            return false;
        }
    }

    http_listen_sock_ = SocketToUintPtr(http_sock);
    https_listen_sock_ = SocketToUintPtr(https_sock);
    bound_http_port_.store(http_port, std::memory_order_release);
    bound_https_port_.store(https_port, std::memory_order_release);
    running_.store(true, std::memory_order_release);

    if (http_sock != kInvalidSignalingSocket) {
        http_accept_thread_ = std::thread([this, http_sock]() {
            AcceptLoop(SocketToUintPtr(http_sock), false);
        });
    }
    if (https_sock != kInvalidSignalingSocket) {
        https_accept_thread_ = std::thread([this, https_sock]() {
            AcceptLoop(SocketToUintPtr(https_sock), true);
        });
    }
    return true;
}

void SignalingServer::Stop() {
    if (!running_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }

    const SignalingSocketHandle hs = UintPtrToSocket(http_listen_sock_);
    const SignalingSocketHandle ss = UintPtrToSocket(https_listen_sock_);
    http_listen_sock_ = SocketToUintPtr(kInvalidSignalingSocket);
    https_listen_sock_ = SocketToUintPtr(kInvalidSignalingSocket);
    if (hs != kInvalidSignalingSocket) {
        ShutdownSignalingSocket(hs);
        CloseSignalingSocket(hs);
    }
    if (ss != kInvalidSignalingSocket) {
        ShutdownSignalingSocket(ss);
        CloseSignalingSocket(ss);
    }

    if (http_accept_thread_.joinable()) {
        http_accept_thread_.join();
    }
    if (https_accept_thread_.joinable()) {
        https_accept_thread_.join();
    }

    ReplaceSession(nullptr);

    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        for (auto& client : active_clients_) {
            if (client) {
                client->Interrupt();
            }
        }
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

    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        active_clients_.clear();
    }

    tls_ctx_.reset();
    bound_http_port_.store(0, std::memory_order_release);
    bound_https_port_.store(0, std::memory_order_release);
}

bool SignalingServer::SendVideoPacket(const core::EncodedPacket& pkt) {
    std::shared_ptr<WebRtcTransport> transport;
    {
        std::lock_guard<std::mutex> lock(session_mutex_);
        if (!active_session_ || active_session_->closed.load(std::memory_order_acquire)) {
            return false;
        }
        transport = active_session_->transport;
    }
    return transport ? transport->SendVideoPacket(pkt) : false;
}

bool SignalingServer::SendAudioPacket(const core::EncodedAudioPacket& pkt) {
    std::shared_ptr<WebRtcTransport> transport;
    {
        std::lock_guard<std::mutex> lock(session_mutex_);
        if (!active_session_ || active_session_->closed.load(std::memory_order_acquire)) {
            return false;
        }
        transport = active_session_->transport;
    }
    return transport ? transport->SendAudioPacket(pkt) : false;
}

void SignalingServer::InjectRtcpStats(double rtt_ms, double packet_loss_pct) {
    std::shared_ptr<WebRtcTransport> transport;
    {
        std::lock_guard<std::mutex> lock(session_mutex_);
        if (!active_session_ || active_session_->closed.load(std::memory_order_acquire)) {
            return;
        }
        transport = active_session_->transport;
    }
    if (transport) {
        transport->InjectRtcpStats(rtt_ms, packet_loss_pct);
    } else if (config_.telemetry != nullptr) {
        config_.telemetry->SetRtcpStats(rtt_ms, packet_loss_pct);
        if (callbacks_.on_rtcp_stats) {
            callbacks_.on_rtcp_stats(rtt_ms, packet_loss_pct);
        }
    }
}

bool SignalingServer::has_active_session() const noexcept {
    std::lock_guard<std::mutex> lock(session_mutex_);
    return active_session_ != nullptr && !active_session_->closed.load(std::memory_order_acquire);
}

SignalingServerStats SignalingServer::Stats() const noexcept {
    return SignalingServerStats{
        .rejected_non_lan_peers = rejected_non_lan_peers_.load(std::memory_order_acquire),
        .rejected_origin_requests = rejected_origin_requests_.load(std::memory_order_acquire),
        .rejected_unauthorized_peers = rejected_unauthorized_peers_.load(std::memory_order_acquire),
        .rejected_takeover_attempts = rejected_takeover_attempts_.load(std::memory_order_acquire),
        .malformed_messages = malformed_messages_.load(std::memory_order_acquire),
        .sessions_started = sessions_started_.load(std::memory_order_acquire),
        .sessions_closed = sessions_closed_.load(std::memory_order_acquire),
        .keyframe_requests = keyframe_requests_.load(std::memory_order_acquire),
    };
}

bool SignalingServer::TryInstallSession(std::shared_ptr<ActiveSession> new_session,
                                        const SignalingClientConn* caller) {
    std::shared_ptr<ActiveSession> old_session;
    {
        std::lock_guard<std::mutex> lock(session_mutex_);
        const bool has_live = active_session_ != nullptr &&
                              !active_session_->closed.load(std::memory_order_acquire) &&
                              active_session_->conn &&
                              !active_session_->conn->is_closed();
        if (has_live && !config_.allow_takeover && active_session_->conn.get() != caller) {
            return false;
        }
        old_session = std::move(active_session_);
        active_session_ = std::move(new_session);
    }
    if (old_session) {
        old_session->Close();
        sessions_closed_.fetch_add(1, std::memory_order_relaxed);
        if (old_session->notified_connected.load(std::memory_order_acquire) &&
            callbacks_.on_session_disconnected) {
            callbacks_.on_session_disconnected();
        }
    }
    return true;
}

void SignalingServer::ReplaceSession(std::shared_ptr<ActiveSession> new_session) {
    std::shared_ptr<ActiveSession> old_session;
    {
        std::lock_guard<std::mutex> lock(session_mutex_);
        old_session = std::move(active_session_);
        active_session_ = std::move(new_session);
    }
    if (old_session) {
        old_session->Close();
        sessions_closed_.fetch_add(1, std::memory_order_relaxed);
        if (old_session->notified_connected.load(std::memory_order_acquire) &&
            callbacks_.on_session_disconnected) {
            callbacks_.on_session_disconnected();
        }
    }
}

void SignalingServer::ClearSession(const ActiveSession* expected_session) {
    std::shared_ptr<ActiveSession> old_session;
    {
        std::lock_guard<std::mutex> lock(session_mutex_);
        if (active_session_.get() != expected_session) {
            return;
        }
        old_session = std::move(active_session_);
    }
    if (old_session) {
        old_session->Close();
        sessions_closed_.fetch_add(1, std::memory_order_relaxed);
        if (old_session->notified_connected.load(std::memory_order_acquire) &&
            callbacks_.on_session_disconnected) {
            callbacks_.on_session_disconnected();
        }
    }
}

void SignalingServer::PruneFinishedWorkers() {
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

void SignalingServer::AcceptLoop(std::uintptr_t listen_sock_val, bool is_tls) {
    const SignalingSocketHandle listen_sock = UintPtrToSocket(listen_sock_val);
    while (running_.load(std::memory_order_acquire)) {
#ifdef _WIN32
        WSAPOLLFD pfd{};
        pfd.fd = listen_sock;
        pfd.events = POLLIN;
#else
        pollfd pfd{};
        pfd.fd = listen_sock;
        pfd.events = POLLIN;
#endif
        if (PollSignalingSockets(&pfd, 1, kSignalingPollTimeoutMs) <= 0) {
            continue;
        }

        sockaddr_in peer_addr{};
#ifdef _WIN32
        int peer_len = sizeof(peer_addr);
#else
        socklen_t peer_len = sizeof(peer_addr);
#endif
        SignalingSocketHandle client_sock =
            ::accept(listen_sock, reinterpret_cast<sockaddr*>(&peer_addr), &peer_len);
        if (client_sock == kInvalidSignalingSocket) {
            continue;
        }

        char ip_buf[INET_ADDRSTRLEN]{};
        const char* ip_ptr = inet_ntop(AF_INET, &peer_addr.sin_addr, ip_buf, sizeof(ip_buf));
        const std::string peer_ip = (ip_ptr != nullptr) ? std::string(ip_ptr) : std::string();
        if (!core::IsAllowedPeerIpv4(peer_ip, config_.network.lan_only)) {
            rejected_non_lan_peers_.fetch_add(1, std::memory_order_relaxed);
            std::cerr << "[ghostdmi] rejected non-LAN peer " << peer_ip
                      << " (pass --allow-non-lan if this is your local Wi-Fi/hotspot)\n";
            CloseSignalingSocket(client_sock);
            continue;
        }

        int nodelay = 1;
#ifdef _WIN32
        ::setsockopt(client_sock, IPPROTO_TCP, TCP_NODELAY,
                     reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
#else
        ::setsockopt(client_sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
#endif

        SSL* ssl = nullptr;
        if (is_tls && tls_ctx_) {
            ssl = SSL_new(tls_ctx_.get());
            if (!ssl) {
                CloseSignalingSocket(client_sock);
                continue;
            }
            SSL_set_fd(ssl, static_cast<int>(client_sock));
            if (SSL_accept(ssl) <= 0) {
                SSL_free(ssl);
                CloseSignalingSocket(client_sock);
                continue;
            }
        }

        auto conn = std::make_shared<SignalingClientConn>(client_sock, ssl, peer_ip);
        {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            active_clients_.push_back(conn);
        }

        PruneFinishedWorkers();
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::lock_guard<std::mutex> lock(workers_mutex_);
        workers_.push_back(WorkerEntry{
            .done = done,
            .thread = std::thread([this, conn, done]() {
                HandleClient(conn);
                {
                    std::lock_guard<std::mutex> clock(clients_mutex_);
                    active_clients_.erase(
                        std::remove(active_clients_.begin(), active_clients_.end(), conn),
                        active_clients_.end());
                }
                done->store(true, std::memory_order_release);
            }),
        });
    }
}

void SignalingServer::HandleClient(std::shared_ptr<SignalingClientConn> conn) {
    std::string req;
    req.reserve(1024);
    char buf[2048];

    while (req.find("\r\n\r\n") == std::string::npos && req.size() < kMaxSignalingHeaderBytes) {
        if (!running_.load(std::memory_order_acquire)) {
            return;
        }
        if (!conn->has_pending_ssl() && !conn->WaitReadable(kSignalingPollTimeoutMs)) {
            continue;
        }
        const int n = conn->Read(buf, sizeof(buf));
        if (n <= 0) {
            return;
        }
        req.append(buf, static_cast<std::size_t>(n));
    }

    const std::size_t hdr_end = req.find("\r\n\r\n");
    if (hdr_end == std::string::npos) {
        return;
    }

    auto head = ParseHttpRequestHead(req.substr(0, hdr_end + 2));
    if (!head) {
        const std::string resp = FormatHttpResponse(400, "Bad Request", "text/plain", "Bad Request");
        (void)conn->WriteAll(resp.data(), resp.size());
        return;
    }

    if (head->method != "GET") {
        const std::string resp =
            FormatHttpResponse(405, "Method Not Allowed", "text/plain", "Method Not Allowed");
        (void)conn->WriteAll(resp.data(), resp.size());
        return;
    }

    const auto upgrade = head->GetHeader("upgrade");
    const auto ws_key = head->GetHeader("sec-websocket-key");
    if (head->path == "/ws" && upgrade && ToLowerAscii(*upgrade) == "websocket" &&
        ws_key && !ws_key->empty()) {
        // 1. Block cross-site WebSocket hijacking (CSWSH).
        const auto origin = head->GetHeader("origin").value_or(std::string_view{});
        const auto host = head->GetHeader("host").value_or(std::string_view{});
        if (!IsAllowedWebSocketOrigin(origin, host)) {
            rejected_origin_requests_.fetch_add(1, std::memory_order_relaxed);
            std::cerr << "[ghostdmi] rejected WebSocket upgrade with mismatched Origin '"
                      << origin << "' (Host: '" << host << "') from " << conn->peer_ip() << '\n';
            const std::string resp = FormatHttpResponse(
                403, "Forbidden", "text/plain", "Cross-origin WebSocket rejected");
            (void)conn->WriteAll(resp.data(), resp.size());
            return;
        }

        // 2. Require pairing token on /ws when authentication is enabled.
        if (config_.require_auth && !IsAuthorizedTokenRequest(*head, auth_token_)) {
            rejected_unauthorized_peers_.fetch_add(1, std::memory_order_relaxed);
            std::cerr << "[ghostdmi] rejected unauthorized WebSocket peer " << conn->peer_ip() << '\n';
            const std::string resp = FormatHttpResponse(
                401, "Unauthorized", "text/plain", "Valid pairing token required");
            (void)conn->WriteAll(resp.data(), resp.size());
            return;
        }

        // 3. Reject session takeover if a viewer is already connected (unless opted in).
        if (has_active_session() && !config_.allow_takeover) {
            rejected_takeover_attempts_.fetch_add(1, std::memory_order_relaxed);
            std::cerr << "[ghostdmi] rejected concurrent viewer " << conn->peer_ip()
                      << " (another viewer is already connected)\n";
            const std::string resp = FormatHttpResponse(
                409, "Conflict", "text/plain", "Another viewer is already connected");
            (void)conn->WriteAll(resp.data(), resp.size());
            return;
        }

        const std::string accept = ComputeWebSocketAccept(*ws_key);
        std::ostringstream resp;
        resp << "HTTP/1.1 101 Switching Protocols\r\n"
             << "Upgrade: websocket\r\n"
             << "Connection: Upgrade\r\n"
             << "Sec-WebSocket-Accept: " << accept << "\r\n\r\n";
        const std::string rs = resp.str();
        if (!conn->WriteAll(rs.data(), rs.size())) {
            return;
        }
        HandleWebSocket(std::move(conn));
        return;
    }

    SignalingHttpContext http_ctx{
        .web_dir = config_.web_dir,
        .lan_only = config_.network.lan_only,
        .enable_tls = config_.enable_tls,
        .require_auth = config_.require_auth,
        .auth_token = auth_token_,
        .default_profile = config_.default_profile,
        .active_session = has_active_session(),
        .telemetry = config_.telemetry,
    };
    HandleSignalingHttpRequest(*conn, *head, http_ctx);
}

void SignalingServer::HandleWebSocket(std::shared_ptr<SignalingClientConn> conn) {
    std::shared_ptr<ActiveSession> session;

    while (running_.load(std::memory_order_acquire) && !conn->is_closed()) {
        auto frame = conn->WsReadMessage(running_);
        if (!frame) {
            break;
        }
        const auto& [opcode, payload] = *frame;
        if (opcode == 0x08) {
            (void)conn->WsSendFrame(0x08, {});
            break;
        }
        if (opcode == 0x09) {
            (void)conn->WsSendFrame(0x0A, payload);
            continue;
        }
        if (opcode != 0x01) {
            continue;
        }

        const auto peek = ParseSignalingMessage(payload);
        if (!peek.ok()) {
            malformed_messages_.fetch_add(1, std::memory_order_relaxed);
            (void)conn->WsSendText(SerializeError(peek.error_detail));
            continue;
        }

        if (peek.message.type == SignalingMessageType::kHello) {
            if (session) {
                ClearSession(session.get());
                session.reset();
            }

            auto new_session = std::make_shared<ActiveSession>(conn, config_.default_profile);
            {
                std::lock_guard<std::mutex> lock(new_session->fsm_mutex);
                const auto res = new_session->fsm.ProcessIncoming(payload);
                if (!res.ok()) {
                    malformed_messages_.fetch_add(1, std::memory_order_relaxed);
                    (void)conn->WsSendText(SerializeError(res.error_detail));
                    continue;
                }
            }

            WebRtcTransportConfig rtc_cfg;
            rtc_cfg.network = config_.network;
            // Honor host default_profile when client did not explicitly pin a profile
            // (or sent "auto" while host explicitly selected Baseline/Main/High).
            const std::string& client_prof = peek.message.profile;
            if (!client_prof.empty() && client_prof != "auto") {
                rtc_cfg.requested_profile = client_prof;
            } else {
                rtc_cfg.requested_profile = config_.default_profile;
            }
            rtc_cfg.video_bitrate_kbps = config_.video_bitrate_kbps;
            rtc_cfg.bind_address = config_.bind_address;
            rtc_cfg.telemetry = config_.telemetry;

            std::weak_ptr<ActiveSession> weak_session = new_session;
            WebRtcTransportCallbacks rtc_cbs;
            rtc_cbs.on_local_description = [weak_session](std::string sdp, std::string /*type*/) {
                auto s = weak_session.lock();
                if (!s || s->closed.load(std::memory_order_acquire)) {
                    return;
                }
                std::optional<std::string> json;
                {
                    std::lock_guard<std::mutex> lock(s->fsm_mutex);
                    json = s->fsm.RecordLocalOffer(sdp);
                }
                if (json) {
                    (void)s->conn->WsSendText(*json);
                }
            };
            rtc_cbs.on_local_candidate = [weak_session](std::string cand, std::string mid) {
                auto s = weak_session.lock();
                if (!s || s->closed.load(std::memory_order_acquire)) {
                    return;
                }
                (void)s->conn->WsSendText(SerializeCandidate(cand, mid));
            };
            rtc_cbs.on_state_change = [this, weak_session](rtc::PeerConnection::State state) {
                auto s = weak_session.lock();
                if (!s || s->closed.load(std::memory_order_acquire)) {
                    return;
                }
                if (state == rtc::PeerConnection::State::Connected) {
                    std::string prof;
                    int pt = 96;
                    {
                        std::lock_guard<std::mutex> lock(s->fsm_mutex);
                        s->fsm.MarkConnected();
                        prof = s->fsm.negotiated_profile();
                        pt = s->fsm.negotiated_payload_type();
                    }
                    if (!s->notified_connected.exchange(true, std::memory_order_acq_rel) &&
                        callbacks_.on_session_connected) {
                        if (prof.empty() && s->transport) {
                            prof = s->transport->negotiated_profile_level_id();
                            pt = s->transport->negotiated_payload_type();
                        }
                        callbacks_.on_session_connected(prof, pt);
                    }
                } else if (state == rtc::PeerConnection::State::Disconnected ||
                           state == rtc::PeerConnection::State::Failed ||
                           state == rtc::PeerConnection::State::Closed) {
                    std::lock_guard<std::mutex> lock(s->fsm_mutex);
                    s->fsm.MarkDisconnected();
                }
            };
            rtc_cbs.on_keyframe_requested = [this, weak_session]() {
                auto s = weak_session.lock();
                if (!s || s->closed.load(std::memory_order_acquire)) {
                    return;
                }
                keyframe_requests_.fetch_add(1, std::memory_order_relaxed);
                if (callbacks_.on_keyframe_requested) {
                    callbacks_.on_keyframe_requested();
                }
            };
            rtc_cbs.on_rtcp_stats = [this, weak_session](double rtt_ms, double loss_pct) {
                auto s = weak_session.lock();
                if (!s || s->closed.load(std::memory_order_acquire)) {
                    return;
                }
                if (callbacks_.on_rtcp_stats) {
                    callbacks_.on_rtcp_stats(rtt_ms, loss_pct);
                }
            };

            new_session->transport = std::make_shared<WebRtcTransport>(rtc_cfg, std::move(rtc_cbs));
            if (!TryInstallSession(new_session, conn.get())) {
                rejected_takeover_attempts_.fetch_add(1, std::memory_order_relaxed);
                (void)conn->WsSendText(SerializeError("Another viewer is already connected"));
                new_session->Close();
                break;
            }
            session = new_session;
            const uint64_t session_num =
                sessions_started_.fetch_add(1, std::memory_order_relaxed) + 1;
            if (session_num > 1 && config_.telemetry != nullptr) {
                config_.telemetry->IncrementSessionReconnectCount(1);
            }

            if (!new_session->transport->StartOffer()) {
                (void)conn->WsSendText(SerializeError("failed to start WebRTC offer"));
                ClearSession(new_session.get());
                session.reset();
            }
            continue;
        }

        if (!session) {
            malformed_messages_.fetch_add(1, std::memory_order_relaxed);
            (void)conn->WsSendText(SerializeError("expected hello before signaling message"));
            continue;
        }

        SignalingParseResult res;
        {
            std::lock_guard<std::mutex> lock(session->fsm_mutex);
            res = session->fsm.ProcessIncoming(payload);
        }
        if (!res.ok()) {
            malformed_messages_.fetch_add(1, std::memory_order_relaxed);
            (void)conn->WsSendText(SerializeError(res.error_detail));
            continue;
        }

        switch (res.message.type) {
            case SignalingMessageType::kAnswer:
                if (session->transport &&
                    !session->transport->SetRemoteDescription(res.message.sdp, "answer")) {
                    malformed_messages_.fetch_add(1, std::memory_order_relaxed);
                    (void)conn->WsSendText(SerializeError("failed to apply SDP answer"));
                }
                break;

            case SignalingMessageType::kCandidate:
                if (session->transport &&
                    !session->transport->AddRemoteCandidate(res.message.candidate,
                                                            res.message.mid)) {
                    (void)conn->WsSendText(SerializeError("ICE candidate rejected"));
                }
                break;

            case SignalingMessageType::kKeyframeRequest:
                keyframe_requests_.fetch_add(1, std::memory_order_relaxed);
                if (config_.telemetry != nullptr) {
                    config_.telemetry->IncrementPliCount(1);
                }
                if (callbacks_.on_keyframe_requested) {
                    callbacks_.on_keyframe_requested();
                }
                break;

            case SignalingMessageType::kError:
                ClearSession(session.get());
                session.reset();
                break;

            default:
                break;
        }
    }

    if (session) {
        ClearSession(session.get());
        session.reset();
    }
}

} // namespace ghostdmi::net
