#include "net/signaling_socket.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#endif

namespace ghostdmi::net {
namespace {

#ifdef _WIN32
struct SignalingWinsockGuard {
    SignalingWinsockGuard() {
        WSADATA wsa{};
        ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }
    ~SignalingWinsockGuard() {
        if (ok) WSACleanup();
    }
    bool ok = false;
};
#endif

bool IsVirtualIfaceName(const char* name) noexcept {
    if (name == nullptr) {
        return false;
    }
    const std::string_view n(name);
    constexpr std::string_view kPrefixes[] = {
        "lo", "docker", "veth", "br-", "virbr", "podman", "cni", "flannel", "calico", "zt", "tailscale"
    };
    for (const auto p : kPrefixes) {
        if (n.rfind(p, 0) == 0) {
            return true;
        }
    }
    return false;
}

bool IsRfc1918String(const std::string& ip) noexcept {
    unsigned int o0 = 0, o1 = 0, o2 = 0, o3 = 0;
    char extra = 0;
    if (std::sscanf(ip.c_str(), "%u.%u.%u.%u%c", &o0, &o1, &o2, &o3, &extra) != 4) {
        return false;
    }
    if (o0 > 255 || o1 > 255 || o2 > 255 || o3 > 255) {
        return false;
    }
    return o0 == 10U ||
           (o0 == 172U && o1 >= 16U && o1 <= 31U) ||
           (o0 == 192U && o1 == 168U);
}

SignalingSocketHandle CreateListenSocket(const std::string& bind_address,
                                         uint16_t requested_port,
                                         uint16_t& out_bound_port) {
    SignalingSocketHandle sock = ::socket(AF_INET, SOCK_STREAM, 0);
    if (sock == kInvalidSignalingSocket) {
        return kInvalidSignalingSocket;
    }

    int yes = 1;
#ifdef _WIN32
    // On Windows, SO_REUSEADDR allows dual-binding an active port; SO_EXCLUSIVEADDRUSE
    // ensures busy ports fail cleanly so allow_port_fallback picks a free port.
    ::setsockopt(sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                 reinterpret_cast<const char*>(&yes), sizeof(yes));
#else
    ::setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(requested_port);
    if (bind_address.empty() || bind_address == "0.0.0.0") {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (::inet_pton(AF_INET, bind_address.c_str(), &addr.sin_addr) != 1) {
        CloseSignalingSocket(sock);
        return kInvalidSignalingSocket;
    }

    if (::bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        ::listen(sock, 16) != 0) {
        CloseSignalingSocket(sock);
        return kInvalidSignalingSocket;
    }

    sockaddr_in actual{};
#ifdef _WIN32
    int actual_len = sizeof(actual);
#else
    socklen_t actual_len = sizeof(actual);
#endif
    if (::getsockname(sock, reinterpret_cast<sockaddr*>(&actual), &actual_len) == 0) {
        out_bound_port = ntohs(actual.sin_port);
    } else {
        out_bound_port = requested_port;
    }
    return sock;
}

} // namespace

void EnsureSignalingWinsock() {
#ifdef _WIN32
    static SignalingWinsockGuard guard;
#endif
}

bool IsLoopbackPeerIpv4(std::string_view ip) noexcept {
    return ip.rfind("127.", 0) == 0;
}

bool IsVirtualAdapterDescription(std::string_view text) noexcept {
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    constexpr std::string_view kBadTokens[] = {
        "vmware", "vmnet", "virtualbox", "vbox", "hyper-v", "vethernet",
        "tailscale", "zerotier", "radmin", "hamachi", "wireguard", "tap-",
        "tun", "wsl", "loopback", "bluetooth", "npcap", "vpn", "teredo",
        "isatap", "miniport", "virtual", "docker"
    };
    for (const auto tok : kBadTokens) {
        if (lower.find(tok) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool IsLikelyVirtualIpv4(const std::string& ip) noexcept {
    unsigned int o0 = 0, o1 = 0, o2 = 0, o3 = 0;
    char extra = 0;
    if (std::sscanf(ip.c_str(), "%u.%u.%u.%u%c", &o0, &o1, &o2, &o3, &extra) != 4) {
        return true;
    }
    // Loopback, APIPA, CGNAT (Tailscale 100.64.0.0/10), Radmin VPN (26.0.0.0/8).
    if (o0 == 127U || (o0 == 169U && o1 == 254U) ||
        (o0 == 100U && o1 >= 64U && o1 <= 127U) ||
        o0 == 26U) {
        return true;
    }
    return false;
}

std::vector<std::string> DetectLanIpv4(bool include_non_rfc1918) {
    std::vector<std::string> ethernet_ips;
    std::vector<std::string> wifi_ips;
    std::vector<std::string> other_ips;
    auto push_unique = [](std::vector<std::string>& dst, const std::string& ip) {
        if (std::find(dst.begin(), dst.end(), ip) == dst.end()) {
            dst.push_back(ip);
        }
    };
    auto maybe_add = [&](const std::string& ip, int priority) {
        if (ip.empty() || IsLikelyVirtualIpv4(ip)) {
            return;
        }
        if (!include_non_rfc1918 && !IsRfc1918String(ip)) {
            return;
        }
        if (priority == 0) push_unique(ethernet_ips, ip);
        else if (priority == 1) push_unique(wifi_ips, ip);
        else push_unique(other_ips, ip);
    };

#ifndef _WIN32
    ifaddrs* ifaddr = nullptr;
    if (getifaddrs(&ifaddr) != 0 || ifaddr == nullptr) {
        return {};
    }
    for (ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
        if (ifa->ifa_addr == nullptr || ifa->ifa_addr->sa_family != AF_INET ||
            IsVirtualIfaceName(ifa->ifa_name)) {
            continue;
        }
        const auto* sa = reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr);
        char buf[INET_ADDRSTRLEN]{};
        if (inet_ntop(AF_INET, &sa->sin_addr, buf, sizeof(buf)) == nullptr) {
            continue;
        }
        const std::string_view name(ifa->ifa_name);
        const int prio = (name.rfind("en", 0) == 0 || name.rfind("eth", 0) == 0) ? 0
                         : (name.rfind("wl", 0) == 0 ? 1 : 2);
        maybe_add(buf, prio);
    }
    freeifaddrs(ifaddr);
#else
    ULONG buf_len = 16384;
    std::vector<unsigned char> buf(buf_len);
    auto* addrs = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
    ULONG rc = ::GetAdaptersAddresses(AF_INET,
                                      GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                          GAA_FLAG_SKIP_DNS_SERVER,
                                      nullptr,
                                      addrs,
                                      &buf_len);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        buf.resize(buf_len);
        addrs = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
        rc = ::GetAdaptersAddresses(AF_INET,
                                    GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                        GAA_FLAG_SKIP_DNS_SERVER,
                                    nullptr,
                                    addrs,
                                    &buf_len);
    }
    if (rc == NO_ERROR) {
        auto wide_to_utf8 = [](const wchar_t* ws) -> std::string {
            if (ws == nullptr || ws[0] == L'\0') return {};
            const int n = ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
            if (n <= 1) return {};
            std::string s(static_cast<std::size_t>(n - 1), '\0');
            ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, s.data(), n, nullptr, nullptr);
            return s;
        };
        for (auto* a = addrs; a != nullptr; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp) continue;
            if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL) continue;
            const std::string desc = wide_to_utf8(a->Description);
            const std::string name = wide_to_utf8(a->FriendlyName);
            if (IsVirtualAdapterDescription(desc) || IsVirtualAdapterDescription(name)) {
                continue;
            }
            const int prio = (a->IfType == IF_TYPE_ETHERNET_CSMACD) ? 0
                             : (a->IfType == IF_TYPE_IEEE80211 ? 1 : 2);
            for (auto* ua = a->FirstUnicastAddress; ua != nullptr; ua = ua->Next) {
                if (ua->Address.lpSockaddr == nullptr ||
                    ua->Address.lpSockaddr->sa_family != AF_INET) {
                    continue;
                }
                const auto* sa = reinterpret_cast<const sockaddr_in*>(ua->Address.lpSockaddr);
                char ip_buf[INET_ADDRSTRLEN]{};
                if (::inet_ntop(AF_INET, &sa->sin_addr, ip_buf, sizeof(ip_buf)) != nullptr) {
                    maybe_add(ip_buf, prio);
                }
            }
        }
    }
#endif

    // Return Ethernet first, then Wi-Fi, capped to at most 2 real LAN IPs (<= 4 HTTP/HTTPS URLs).
    std::vector<std::string> ips;
    for (const auto& ip : ethernet_ips) {
        if (ips.size() >= 2) break;
        push_unique(ips, ip);
    }
    for (const auto& ip : wifi_ips) {
        if (ips.size() >= 2) break;
        push_unique(ips, ip);
    }
    if (ips.empty()) {
        for (const auto& ip : other_ips) {
            if (ips.size() >= 2) break;
            push_unique(ips, ip);
        }
    }
    return ips;
}

std::uintptr_t SocketToUintPtr(SignalingSocketHandle s) noexcept {
    return static_cast<std::uintptr_t>(s);
}

SignalingSocketHandle UintPtrToSocket(std::uintptr_t v) noexcept {
    return static_cast<SignalingSocketHandle>(v);
}

SignalingSocketHandle CreateSignalingListenSocketWithFallback(const std::string& bind_address,
                                                              uint16_t requested_port,
                                                              uint16_t forbidden_port,
                                                              bool allow_fallback,
                                                              uint16_t& out_bound_port) {
    out_bound_port = 0;
    if (requested_port == 0U || requested_port != forbidden_port) {
        SignalingSocketHandle sock = CreateListenSocket(bind_address, requested_port, out_bound_port);
        if (sock != kInvalidSignalingSocket && out_bound_port != forbidden_port) {
            return sock;
        }
        if (sock != kInvalidSignalingSocket) {
            CloseSignalingSocket(sock);
            out_bound_port = 0;
        }
    }
    if (!allow_fallback) {
        return kInvalidSignalingSocket;
    }

    if (requested_port != 0U) {
        for (uint32_t offset = 1U; offset <= 32U; ++offset) {
            const uint32_t candidate = static_cast<uint32_t>(requested_port) + offset;
            if (candidate > 65535U || candidate == forbidden_port) {
                continue;
            }
            SignalingSocketHandle sock = CreateListenSocket(
                bind_address, static_cast<uint16_t>(candidate), out_bound_port);
            if (sock != kInvalidSignalingSocket) {
                return sock;
            }
        }
    }

    for (int attempt = 0; attempt < 4; ++attempt) {
        SignalingSocketHandle sock = CreateListenSocket(bind_address, 0U, out_bound_port);
        if (sock != kInvalidSignalingSocket && out_bound_port != forbidden_port) {
            return sock;
        }
        if (sock != kInvalidSignalingSocket) {
            CloseSignalingSocket(sock);
            out_bound_port = 0;
        }
    }
    return kInvalidSignalingSocket;
}

SignalingClientConn::SignalingClientConn(SignalingSocketHandle s, SSL* ssl_handle, std::string peer_ip)
    : sock_(s), ssl_(ssl_handle), peer_ip_(std::move(peer_ip)) {}

SignalingClientConn::~SignalingClientConn() {
    Close();
}

void SignalingClientConn::Close() noexcept {
    std::lock_guard<std::mutex> rlock(write_mutex_);
    std::lock_guard<std::mutex> slock(sock_mutex_);
    if (closed_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    if (ssl_ != nullptr) {
        SSL_shutdown(ssl_);
        SSL_free(ssl_);
        ssl_ = nullptr;
    }
    if (sock_ != kInvalidSignalingSocket) {
        ShutdownSignalingSocket(sock_);
        CloseSignalingSocket(sock_);
        sock_ = kInvalidSignalingSocket;
    }
}

void SignalingClientConn::Interrupt() noexcept {
    std::lock_guard<std::mutex> slock(sock_mutex_);
    interrupted_.store(true, std::memory_order_release);
    if (sock_ != kInvalidSignalingSocket) {
        ShutdownSignalingSocket(sock_);
    }
}

bool SignalingClientConn::WaitReadable(int timeout_ms) const noexcept {
    SignalingSocketHandle s = kInvalidSignalingSocket;
    {
        std::lock_guard<std::mutex> slock(sock_mutex_);
        if (closed_.load(std::memory_order_acquire) || sock_ == kInvalidSignalingSocket) {
            return false;
        }
        s = sock_;
    }
#ifdef _WIN32
    WSAPOLLFD pfd{};
    pfd.fd = s;
    pfd.events = POLLIN;
#else
    pollfd pfd{};
    pfd.fd = s;
    pfd.events = POLLIN;
#endif
    return PollSignalingSockets(&pfd, 1, timeout_ms) > 0;
}

int SignalingClientConn::Read(void* buf, std::size_t len) noexcept {
    if (closed_.load(std::memory_order_acquire) || interrupted_.load(std::memory_order_acquire)) {
        return -1;
    }
    if (ssl_ != nullptr) {
        return SSL_read(ssl_, buf, static_cast<int>(len));
    }
#ifdef _WIN32
    return ::recv(sock_, static_cast<char*>(buf), static_cast<int>(len), 0);
#else
    return static_cast<int>(::recv(sock_, buf, len, 0));
#endif
}

bool SignalingClientConn::ReadExact(void* buf,
                                    std::size_t len,
                                    const std::atomic<bool>& running) noexcept {
    auto* dst = static_cast<uint8_t*>(buf);
    std::size_t got = 0;
    while (got < len) {
        if (!running.load(std::memory_order_acquire) ||
            closed_.load(std::memory_order_acquire) ||
            interrupted_.load(std::memory_order_acquire)) {
            return false;
        }
        if (!has_pending_ssl()) {
            if (!WaitReadable(kSignalingPollTimeoutMs)) {
                continue;
            }
        }
        const int n = Read(dst + got, len - got);
        if (n <= 0) {
            return false;
        }
        got += static_cast<std::size_t>(n);
    }
    return true;
}

bool SignalingClientConn::WriteAll(const void* buf, std::size_t len) noexcept {
    std::lock_guard<std::mutex> lock(write_mutex_);
    if (closed_.load(std::memory_order_acquire) || sock_ == kInvalidSignalingSocket) {
        return false;
    }
    const auto* src = static_cast<const uint8_t*>(buf);
    std::size_t sent = 0;
    while (sent < len) {
        int n = 0;
        if (ssl_ != nullptr) {
            n = SSL_write(ssl_, src + sent, static_cast<int>(len - sent));
        } else {
#ifdef _WIN32
            n = ::send(sock_, reinterpret_cast<const char*>(src + sent),
                       static_cast<int>(len - sent), 0);
#else
            n = static_cast<int>(::send(sock_, src + sent, len - sent, MSG_NOSIGNAL));
#endif
        }
        if (n <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

bool SignalingClientConn::WsSendFrame(uint8_t opcode, std::string_view payload) noexcept {
    std::string frame;
    frame.reserve(payload.size() + 10);
    frame.push_back(static_cast<char>(0x80U | (opcode & 0x0FU)));
    const std::size_t len = payload.size();
    if (len <= 125) {
        frame.push_back(static_cast<char>(len));
    } else if (len <= 65535) {
        frame.push_back(static_cast<char>(126));
        frame.push_back(static_cast<char>((len >> 8) & 0xFF));
        frame.push_back(static_cast<char>(len & 0xFF));
    } else {
        frame.push_back(static_cast<char>(127));
        for (int shift = 56; shift >= 0; shift -= 8) {
            frame.push_back(static_cast<char>((static_cast<uint64_t>(len) >> shift) & 0xFF));
        }
    }
    frame.append(payload);
    return WriteAll(frame.data(), frame.size());
}

std::optional<std::pair<uint8_t, std::string>> SignalingClientConn::WsReadMessage(
    const std::atomic<bool>& running) {
    std::string assembled;
    uint8_t assembled_opcode = 0;

    while (true) {
        uint8_t hdr[2]{};
        if (!ReadExact(hdr, 2, running)) {
            return std::nullopt;
        }

        const bool fin = (hdr[0] & 0x80U) != 0;
        const uint8_t opcode = static_cast<uint8_t>(hdr[0] & 0x0FU);
        const bool masked = (hdr[1] & 0x80U) != 0;
        uint64_t len = static_cast<uint64_t>(hdr[1] & 0x7FU);
        if (!masked) {
            return std::nullopt;
        }

        if (len == 126) {
            uint8_t ext[2]{};
            if (!ReadExact(ext, 2, running)) {
                return std::nullopt;
            }
            len = (static_cast<uint64_t>(ext[0]) << 8U) | ext[1];
        } else if (len == 127) {
            uint8_t ext[8]{};
            if (!ReadExact(ext, 8, running)) {
                return std::nullopt;
            }
            len = 0;
            for (int i = 0; i < 8; ++i) {
                len = (len << 8U) | ext[i];
            }
        }

        if (len > kMaxSignalingFrameBytes) {
            return std::nullopt;
        }

        uint8_t mask[4]{};
        if (!ReadExact(mask, 4, running)) {
            return std::nullopt;
        }

        std::string chunk(static_cast<std::size_t>(len), '\0');
        if (len > 0 && !ReadExact(chunk.data(), static_cast<std::size_t>(len), running)) {
            return std::nullopt;
        }
        for (std::size_t i = 0; i < chunk.size(); ++i) {
            chunk[i] = static_cast<char>(static_cast<uint8_t>(chunk[i]) ^ mask[i % 4]);
        }

        if (opcode == 0x08 || opcode == 0x09 || opcode == 0x0A) {
            return std::make_pair(opcode, std::move(chunk));
        }

        if (opcode != 0x00) {
            assembled_opcode = opcode;
            assembled = std::move(chunk);
        } else {
            if (assembled.size() + chunk.size() > kMaxSignalingFrameBytes) {
                return std::nullopt;
            }
            assembled.append(chunk);
        }

        if (fin) {
            return std::make_pair(assembled_opcode, std::move(assembled));
        }
    }
}

} // namespace ghostdmi::net
