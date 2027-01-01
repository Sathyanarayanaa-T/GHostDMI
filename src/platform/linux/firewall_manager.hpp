#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ghostdmi::platform::linux_cap {

struct LocalSubnetInfo {
    std::string cidr;
    std::string iface;
    bool is_rfc1918 = false;
    bool allowed_with_opt_in = false; // non-RFC1918 with /16../32 prefix
};

struct FirewallExecResult {
    bool ok = false;
    bool cancelled = false;
    int exit_code = -1;
    std::string message;
};

/// Returns true if `cidr` is a canonical IPv4 CIDR strictly within RFC1918.
[[nodiscard]] bool IsRfc1918Cidr(std::string_view cidr) noexcept;

/// Parses `ip -4 route show proto kernel scope link` output into non-virtual local subnets.
[[nodiscard]] std::vector<LocalSubnetInfo> ParseIpRouteSubnets(std::string_view route_output);

/// Locates `ghostdmi-firewall.sh` relative to the running executable or repo root.
[[nodiscard]] std::filesystem::path ResolveFirewallScriptPath(const char* argv0);

/// Detects active non-virtual IPv4 subnets by running `ip` (read-only, no shell).
[[nodiscard]] std::vector<LocalSubnetInfo> DetectLocalIpv4Subnets();

/// Returns true if `pkexec` is available on PATH (or if already running as root).
[[nodiscard]] bool CanRunPrivilegedFirewallHelper() noexcept;

/// Returns true if `ufw` is installed on PATH.
[[nodiscard]] bool IsUfwAvailable() noexcept;

/// Builds a safe copyable shell command for manual fallback.
[[nodiscard]] std::string BuildManualFirewallCommand(const std::filesystem::path& script_path,
                                                     std::string_view action,
                                                     uint16_t http_port,
                                                     uint16_t https_port,
                                                     uint16_t udp_begin,
                                                     uint16_t udp_end,
                                                     bool allow_non_rfc1918);

/// Runs `ghostdmi-firewall.sh up` or `down` via `pkexec` (never `sudo`, never a shell).
[[nodiscard]] FirewallExecResult RunFirewallHelper(const std::filesystem::path& script_path,
                                                   std::string_view action,
                                                   uint16_t http_port,
                                                   uint16_t https_port,
                                                   uint16_t udp_begin,
                                                   uint16_t udp_end,
                                                   bool allow_non_rfc1918);

} // namespace ghostdmi::platform::linux_cap
