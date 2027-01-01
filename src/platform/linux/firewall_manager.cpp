#include "platform/linux/firewall_manager.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sstream>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace ghostdmi::platform::linux_cap {
namespace {

bool IsVirtualIface(std::string_view name) noexcept {
    constexpr std::string_view kPrefixes[] = {
        "lo", "docker", "veth", "br-", "virbr", "podman", "cni", "flannel", "calico", "zt", "tailscale"
    };
    for (const auto p : kPrefixes) {
        if (name.rfind(p, 0) == 0) {
            return true;
        }
    }
    return false;
}

bool ParseIpv4Cidr(std::string_view cidr, uint32_t& network_out, uint32_t& last_out, int& prefix_out) noexcept {
    const std::size_t slash = cidr.find('/');
    if (slash == std::string_view::npos || slash == 0 || slash + 1 >= cidr.size()) {
        return false;
    }
    const std::string_view ip_part = cidr.substr(0, slash);
    const std::string_view pfx_part = cidr.substr(slash + 1);
    if (pfx_part.size() > 2) {
        return false;
    }
    int prefix = 0;
    for (char ch : pfx_part) {
        if (!std::isdigit(static_cast<unsigned char>(ch))) {
            return false;
        }
        prefix = prefix * 10 + (ch - '0');
    }
    if (prefix < 0 || prefix > 32) {
        return false;
    }

    uint32_t ip = 0;
    int dots = 0;
    std::size_t start = 0;
    while (start <= ip_part.size()) {
        const std::size_t dot = ip_part.find('.', start);
        const std::string_view oct_s =
            (dot == std::string_view::npos) ? ip_part.substr(start) : ip_part.substr(start, dot - start);
        if (oct_s.empty() || oct_s.size() > 3) {
            return false;
        }
        int oct = 0;
        for (char ch : oct_s) {
            if (!std::isdigit(static_cast<unsigned char>(ch))) {
                return false;
            }
            oct = oct * 10 + (ch - '0');
        }
        if (oct < 0 || oct > 255) {
            return false;
        }
        ip = (ip << 8U) | static_cast<uint32_t>(oct);
        if (dot == std::string_view::npos) {
            break;
        }
        ++dots;
        start = dot + 1;
    }
    if (dots != 3) {
        return false;
    }

    const uint32_t mask = (prefix == 0) ? 0U : (0xFFFFFFFFU << (32 - prefix));
    if ((ip & mask) != ip) {
        return false; // non-canonical host bits
    }
    network_out = ip;
    last_out = ip | (~mask);
    prefix_out = prefix;
    return true;
}

bool InRfc1918Range(uint32_t net, uint32_t last) noexcept {
    const auto in_10 = [](uint32_t a) { return (a & 0xFF000000U) == 0x0A000000U; };
    const auto in_172 = [](uint32_t a) { return (a & 0xFFF00000U) == 0xAC100000U; };
    const auto in_192 = [](uint32_t a) { return (a & 0xFFFF0000U) == 0xC0A80000U; };
    return (in_10(net) && in_10(last)) ||
           (in_172(net) && in_172(last)) ||
           (in_192(net) && in_192(last));
}

bool FindExecutableOnPath(std::string_view name) noexcept {
    if (name.find('/') != std::string_view::npos) {
        return ::access(std::string(name).c_str(), X_OK) == 0;
    }
    const char* path_env = std::getenv("PATH");
    if (path_env == nullptr || path_env[0] == '\0') {
        return false;
    }
    std::string_view remaining(path_env);
    while (!remaining.empty()) {
        const std::size_t sep = remaining.find(':');
        const std::string_view dir =
            (sep == std::string_view::npos) ? remaining : remaining.substr(0, sep);
        if (!dir.empty()) {
            std::filesystem::path cand = std::filesystem::path(dir) / name;
            if (::access(cand.c_str(), X_OK) == 0) {
                return true;
            }
        }
        if (sep == std::string_view::npos) {
            break;
        }
        remaining.remove_prefix(sep + 1);
    }
    return false;
}

std::string RunProcessCaptureOutput(const std::vector<std::string>& args, int& exit_code_out) {
    exit_code_out = -1;
    if (args.empty()) {
        return {};
    }

    int pipe_fds[2]{-1, -1};
    if (::pipe(pipe_fds) != 0) {
        return {};
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipe_fds[0]);
        ::close(pipe_fds[1]);
        return {};
    }

    if (pid == 0) {
        ::close(pipe_fds[0]);
        ::dup2(pipe_fds[1], STDOUT_FILENO);
        ::dup2(pipe_fds[1], STDERR_FILENO);
        ::close(pipe_fds[1]);

        const int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::close(devnull);
        }

        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        _exit(127);
    }

    ::close(pipe_fds[1]);
    std::string output;
    char buf[1024];
    while (true) {
        const ssize_t n = ::read(pipe_fds[0], buf, sizeof(buf));
        if (n > 0) {
            if (output.size() < 16384) {
                output.append(buf, static_cast<std::size_t>(n));
            }
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    ::close(pipe_fds[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return output;
        }
    }
    if (WIFEXITED(status)) {
        exit_code_out = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        exit_code_out = 128 + WTERMSIG(status);
    }
    return output;
}

std::string Trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return std::string(s);
}

} // namespace

bool IsRfc1918Cidr(std::string_view cidr) noexcept {
    uint32_t net = 0;
    uint32_t last = 0;
    int prefix = 0;
    if (!ParseIpv4Cidr(cidr, net, last, prefix)) {
        return false;
    }
    if (prefix < 8 || prefix > 32) {
        return false;
    }
    return InRfc1918Range(net, last);
}

std::vector<LocalSubnetInfo> ParseIpRouteSubnets(std::string_view route_output) {
    std::vector<LocalSubnetInfo> out;
    std::istringstream iss{std::string(route_output)};
    std::string line;
    while (std::getline(iss, line)) {
        std::istringstream lss(line);
        std::string cidr;
        if (!(lss >> cidr)) {
            continue;
        }
        std::string tok;
        std::string iface;
        while (lss >> tok) {
            if (tok == "dev" && (lss >> iface)) {
                break;
            }
        }
        if (iface.empty() || IsVirtualIface(iface)) {
            continue;
        }
        uint32_t net = 0;
        uint32_t last = 0;
        int prefix = 0;
        if (!ParseIpv4Cidr(cidr, net, last, prefix) || prefix < 8) {
            continue;
        }
        const bool rfc1918 = InRfc1918Range(net, last);
        const bool already_seen = std::any_of(out.begin(), out.end(), [&](const LocalSubnetInfo& e) {
            return e.cidr == cidr;
        });
        if (already_seen) {
            continue;
        }
        out.push_back(LocalSubnetInfo{
            .cidr = std::move(cidr),
            .iface = std::move(iface),
            .is_rfc1918 = rfc1918,
            .allowed_with_opt_in = !rfc1918 && prefix >= 16,
        });
    }
    return out;
}

std::filesystem::path ResolveFirewallScriptPath(const char* argv0) {
    std::error_code ec;
    const std::filesystem::path cwd_script = std::filesystem::path("scripts/linux/ghostdmi-firewall.sh");
    if (std::filesystem::is_regular_file(cwd_script, ec) && !ec) {
        return std::filesystem::weakly_canonical(cwd_script, ec);
    }
    if (argv0 != nullptr && argv0[0] != '\0') {
        const auto exe = std::filesystem::weakly_canonical(std::filesystem::path(argv0), ec);
        if (!ec && exe.has_parent_path()) {
            const auto exe_dir = exe.parent_path();
            const std::filesystem::path candidates[] = {
                exe_dir / ".." / "share" / "ghostdmi" / "ghostdmi-firewall.sh",
                exe_dir / ".." / ".." / "scripts" / "linux" / "ghostdmi-firewall.sh",
            };
            for (const auto& c : candidates) {
                ec.clear();
                if (std::filesystem::is_regular_file(c, ec) && !ec) {
                    return std::filesystem::weakly_canonical(c, ec);
                }
            }
        }
    }
    return {};
}

std::vector<LocalSubnetInfo> DetectLocalIpv4Subnets() {
    if (!FindExecutableOnPath("ip")) {
        return {};
    }
    int rc = -1;
    const std::string output =
        RunProcessCaptureOutput({"ip", "-4", "route", "show", "proto", "kernel", "scope", "link"}, rc);
    if (rc != 0) {
        return {};
    }
    return ParseIpRouteSubnets(output);
}

bool CanRunPrivilegedFirewallHelper() noexcept {
    if (::geteuid() == 0) {
        return true;
    }
    return FindExecutableOnPath("pkexec");
}

bool IsUfwAvailable() noexcept {
    return FindExecutableOnPath("ufw");
}

std::string BuildManualFirewallCommand(const std::filesystem::path& script_path,
                                       std::string_view action,
                                       uint16_t http_port,
                                       uint16_t https_port,
                                       uint16_t udp_begin,
                                       uint16_t udp_end,
                                       bool allow_non_rfc1918) {
    const std::string sp = script_path.empty() ? "scripts/linux/ghostdmi-firewall.sh" : script_path.string();
    std::ostringstream oss;
    oss << "sudo " << sp << ' ' << action;
    if (action == "up") {
        if (allow_non_rfc1918) {
            oss << " --allow-non-rfc1918";
        }
        if (http_port > 0) {
            oss << " --http-port " << http_port;
        }
        if (https_port > 0) {
            oss << " --https-port " << https_port;
        }
        if (udp_begin > 0 && udp_end >= udp_begin) {
            oss << " --udp-range " << udp_begin << ':' << udp_end;
        }
    }
    return oss.str();
}

FirewallExecResult RunFirewallHelper(const std::filesystem::path& script_path,
                                     std::string_view action,
                                     uint16_t http_port,
                                     uint16_t https_port,
                                     uint16_t udp_begin,
                                     uint16_t udp_end,
                                     bool allow_non_rfc1918) {
    std::error_code ec;
    if (script_path.empty() || !std::filesystem::is_regular_file(script_path, ec) || ec) {
        return {false, false, -1, "Firewall helper script (ghostdmi-firewall.sh) was not found."};
    }
    if (action != "up" && action != "down") {
        return {false, false, -1, "Invalid firewall action."};
    }
    if (!IsUfwAvailable()) {
        return {false, false, -1, "'ufw' is not installed on this system."};
    }
    if (!CanRunPrivilegedFirewallHelper()) {
        return {false, false, -1,
                "Graphical privilege helper 'pkexec' was not found. Use the manual command below."};
    }

    std::vector<std::string> cmd;
    if (::geteuid() != 0) {
        cmd.emplace_back("pkexec");
    }
    cmd.push_back(script_path.string());
    cmd.emplace_back(action);
    if (action == "up") {
        if (allow_non_rfc1918) {
            cmd.emplace_back("--allow-non-rfc1918");
        }
        if (http_port > 0) {
            cmd.emplace_back("--http-port");
            cmd.push_back(std::to_string(http_port));
        }
        if (https_port > 0) {
            cmd.emplace_back("--https-port");
            cmd.push_back(std::to_string(https_port));
        }
        if (udp_begin > 0 && udp_end >= udp_begin) {
            cmd.emplace_back("--udp-range");
            cmd.push_back(std::to_string(udp_begin) + ":" + std::to_string(udp_end));
        }
    }

    int rc = -1;
    const std::string output = Trim(RunProcessCaptureOutput(cmd, rc));
    if (rc == 0) {
        return {true, false, 0,
                action == "up"
                    ? (output.empty() ? "LAN firewall ports opened." : output)
                    : "GHOSTDMI-MANAGED firewall rules removed."};
    }
    // pkexec returns 126 when the user dismisses/cancels authentication.
    if (rc == 126) {
        return {false, true, rc, "Authentication was cancelled. Firewall rules were not changed."};
    }
    return {false, false, rc,
            output.empty()
                ? "Firewall helper failed (exit code " + std::to_string(rc) + ")."
                : output};
}

} // namespace ghostdmi::platform::linux_cap
