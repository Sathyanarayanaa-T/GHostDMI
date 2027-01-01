# Security Policy

## Supported Versions

| Version | Supported |
| --- | --- |
| `v0.1.x` / `master` | Yes |
| Earlier pre-release spikes | No |

## Reporting a Vulnerability

Do **not** open a public GitHub issue for security vulnerabilities.

Use GitHub's **Private Vulnerability Reporting** (enabled on this repository):

https://github.com/Sathyanarayanaa-T/GHostDMI/security/advisories/new

Please include:

- Affected version, commit SHA, or release artifact (`AppImage`, `windows-x64.zip`, or source build)
- Operating system, desktop environment/compositor (for Linux), and browser/TV model if relevant
- Minimal steps to reproduce and expected vs actual behavior
- Any relevant redacted logs or configuration flags (remove pairing tokens and real LAN IPs before submitting)

## Response Timeline

- **Initial acknowledgment:** within **7 days** of report receipt. *(Maintainer: adjust this commitment if your availability differs.)*
- **Triage & fix:** severity assessment, fix development on a private branch/advisory fork when warranted, and coordinated disclosure once a patched release is available.

## Security Scope

Areas especially relevant to GHostDMI:

- Pairing-token authentication bypass on `/ws` or non-loopback `/metrics`
- Cross-site WebSocket hijacking (`Origin == Host` validation) or session takeover bypass
- Loopback Host Control UI (`127.0.0.1:18080`) CSRF (`X-GHostDMI-Token`), CSP, or binding bypass
- LAN-only peer IP filtering (`--lan-only`) and firewall rule scripts (`scripts/linux/ghostdmi-firewall.sh`, Windows `netsh` UAC helper)
- Privilege escalation or unsafe argument handling around `pkexec` / UAC firewall helpers
- Memory safety, parsing bugs, or crashes in HTTP, WebSocket, SDP, signaling, or media code

## Out of Scope

- Risks inherent to accepting the self-signed HTTPS/WSS certificate prompt on a local LAN TV browser
- Running intentionally with `--no-auth`, `--allow-non-lan`, or `--allow-takeover`
- Vulnerabilities exclusively inside upstream OS drivers or TV browser firmware (please report those upstream)
