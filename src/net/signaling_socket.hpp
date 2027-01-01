#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <openssl/ssl.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using SignalingSocketHandle = SOCKET;
constexpr SignalingSocketHandle kInvalidSignalingSocket = INVALID_SOCKET;
inline int CloseSignalingSocket(SignalingSocketHandle s) { return closesocket(s); }
inline int ShutdownSignalingSocket(SignalingSocketHandle s) { return shutdown(s, SD_BOTH); }
inline int PollSignalingSockets(WSAPOLLFD* fds, unsigned long nfds, int timeout_ms) {
    return WSAPoll(fds, nfds, timeout_ms);
}
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using SignalingSocketHandle = int;
constexpr SignalingSocketHandle kInvalidSignalingSocket = -1;
inline int CloseSignalingSocket(SignalingSocketHandle s) { return ::close(s); }
inline int ShutdownSignalingSocket(SignalingSocketHandle s) { return ::shutdown(s, SHUT_RDWR); }
inline int PollSignalingSockets(pollfd* fds, nfds_t nfds, int timeout_ms) {
    return ::poll(fds, nfds, timeout_ms);
}
#endif

namespace ghostdmi::net {

inline constexpr int kSignalingPollTimeoutMs = 100;
inline constexpr std::size_t kMaxSignalingHeaderBytes = 16384;
inline constexpr std::size_t kMaxSignalingFrameBytes = 128 * 1024;

void EnsureSignalingWinsock();
[[nodiscard]] bool IsLoopbackPeerIpv4(std::string_view ip) noexcept;
[[nodiscard]] std::vector<std::string> DetectLanIpv4(bool include_non_rfc1918);

[[nodiscard]] std::uintptr_t SocketToUintPtr(SignalingSocketHandle s) noexcept;
[[nodiscard]] SignalingSocketHandle UintPtrToSocket(std::uintptr_t v) noexcept;

[[nodiscard]] SignalingSocketHandle CreateSignalingListenSocketWithFallback(
    const std::string& bind_address,
    uint16_t requested_port,
    uint16_t forbidden_port,
    bool allow_fallback,
    uint16_t& out_bound_port);

/// Thread-safe TCP/TLS client connection supporting HTTP responses and RFC 6455 WebSocket frames.
class SignalingClientConn {
public:
    SignalingClientConn(SignalingSocketHandle s, SSL* ssl_handle, std::string peer_ip);
    ~SignalingClientConn();

    SignalingClientConn(const SignalingClientConn&) = delete;
    SignalingClientConn& operator=(const SignalingClientConn&) = delete;

    void Close() noexcept;
    void Interrupt() noexcept;
    [[nodiscard]] bool WaitReadable(int timeout_ms) const noexcept;
    [[nodiscard]] int Read(void* buf, std::size_t len) noexcept;
    [[nodiscard]] bool ReadExact(void* buf, std::size_t len, const std::atomic<bool>& running) noexcept;
    [[nodiscard]] bool WriteAll(const void* buf, std::size_t len) noexcept;
    [[nodiscard]] bool WsSendFrame(uint8_t opcode, std::string_view payload) noexcept;
    [[nodiscard]] bool WsSendText(std::string_view text) noexcept { return WsSendFrame(0x01, text); }
    [[nodiscard]] std::optional<std::pair<uint8_t, std::string>> WsReadMessage(
        const std::atomic<bool>& running);

    [[nodiscard]] const std::string& peer_ip() const noexcept { return peer_ip_; }
    [[nodiscard]] bool is_loopback() const noexcept { return IsLoopbackPeerIpv4(peer_ip_); }
    [[nodiscard]] bool is_closed() const noexcept { return closed_.load(std::memory_order_acquire); }
    [[nodiscard]] bool has_pending_ssl() const noexcept {
        return ssl_ != nullptr && SSL_pending(ssl_) > 0;
    }

private:
    mutable std::mutex sock_mutex_;
    std::mutex write_mutex_;
    SignalingSocketHandle sock_ = kInvalidSignalingSocket;
    SSL* ssl_ = nullptr;
    std::string peer_ip_;
    std::atomic<bool> closed_{false};
    std::atomic<bool> interrupted_{false};
};

} // namespace ghostdmi::net
