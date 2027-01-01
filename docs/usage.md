# Usage & CLI

## Host Control UI

Both Linux and Windows launch the loopback-only (`127.0.0.1`) **Host Control UI** at `http://127.0.0.1:18080/` when started with zero arguments or `--ui`:

=== "Linux"

    ```bash
    # Prebuilt v0.1.0 AppImage (add --appimage-extract-and-run if fuse2 is missing)
    ./llgss-0.1.0-x86_64.AppImage

    # Source build
    ./build/linux-release/ghostdmi
    ```

=== "Windows"

    ```powershell
    # Prebuilt v0.1.0 portable ZIP (ghostdmi.exe on future releases)
    .\llgss.exe

    # Source build (from repository root so web/ resolves automatically)
    .\build\windows-msvc-release\ghostdmi.exe
    ```

Inside the Control UI you can:

- Choose capture options, display target (Windows), H.264 profile, encoder backend, bitrate, and audio settings.
- Open the **Firewall & LAN Access** card to add temporary LAN-only firewall rules via desktop `pkexec` (Linux `ufw`, removed automatically on Stop/exit) or native Windows **UAC** (`netsh`).
- View or copy the per-run pairing token and ready-to-open viewer URLs (or toggle authentication and LAN-only filtering).

## Connecting from Your TV or Browser

1. In the Host Control UI, pick your capture display/options and click **Start Streaming**. On Linux, approve the XDG ScreenCast portal prompt; a `restore_token` is saved atomically to `~/.local/state/ghostdmi/portal_token` with `0600` permissions.
2. Copy one of the displayed **`https://...`** URLs (recommended for LG webOS; accept the self-signed certificate prompt once) or **`http://...`** URLs. GHostDMI filters out loopback, tunnel, and VPN adapters (such as VMware, VirtualBox, Hyper-V, WSL, Tailscale, ZeroTier, and WireGuard) and displays at most 2 real LAN/Wi-Fi IPs (Ethernet first, then Wi-Fi).
3. If pairing-token auth is enabled (default), use the URL containing `?token=...` or paste the pairing token into the viewer prompt.
4. On an LG TV, enable **Game Mode** for the lowest display scanout latency.

### Viewer Controls

- **`m` key** (or HUD button): toggle the live stats overlay (WS/ICE state, resolution, FPS, jitter-buffer delay, decoded frames, audio state, negotiated H.264 profile, and `/metrics`).
- **Unmute / `Space` / `Enter`:** unlock autoplay audio if paused by the browser.
- **Keyframe button:** manually request an immediate IDR keyframe.

## Headless / CLI Mode

=== "Linux"

    ```bash
    # With ufw active: adds temporary LAN-only GHOSTDMI-MANAGED rules, runs unprivileged, cleans up on exit
    ./scripts/linux/run-with-firewall.sh -- \
      ./build/linux-release/ghostdmi --profile auto

    # Non-RFC1918 local Wi-Fi/campus subnet (/16-/32; still rejects 0.0.0.0/0 and /8)
    ./scripts/linux/run-with-firewall.sh -- \
      ./build/linux-release/ghostdmi --allow-non-lan --profile auto

    # Explicit subnet(s)
    ./scripts/linux/run-with-firewall.sh --subnet 192.168.1.0/24 -- \
      ./build/linux-release/ghostdmi --profile auto

    # Without ufw (or when ports are already allowed on LAN)
    ./build/linux-release/ghostdmi --profile auto

    # Synthetic 1080p60 NV12 test pattern + 440 Hz stereo audio (no display/portal needed)
    ./build/linux-release/ghostdmi --synthetic --bind 127.0.0.1 --profile auto
    ```

    See [`scripts/linux/ghostdmi.service.example`](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/scripts/linux/ghostdmi.service.example) for an example systemd user unit.

=== "Windows"

    ```powershell
    # Default: primary monitor, DXGI zero-copy D3D11 + WASAPI loopback audio
    .\build\windows-msvc-release\ghostdmi.exe --profile auto

    # Specific monitor ID or friendly name
    .\build\windows-msvc-release\ghostdmi.exe --display "\\.\DISPLAY2" --profile auto

    # Force CPU NV12 staging fallback
    .\build\windows-msvc-release\ghostdmi.exe --force-shm --profile auto

    # Override WASAPI render device or disable audio
    .\build\windows-msvc-release\ghostdmi.exe --audio-target "Headphones" --profile auto
    .\build\windows-msvc-release\ghostdmi.exe --no-audio --profile auto

    # Synthetic test pattern (no display required)
    .\build\windows-msvc-release\ghostdmi.exe --synthetic --bind 127.0.0.1 --profile auto
    ```

    **Manual Windows Defender Firewall rules (elevated PowerShell):**

    ```powershell
    New-NetFirewallRule -DisplayName "GHostDMI Signaling (TCP LAN)" -Direction Inbound -Action Allow -Protocol TCP -LocalPort 8080,8443 -RemoteAddress LocalSubnet -Profile Private
    New-NetFirewallRule -DisplayName "GHostDMI WebRTC Media (UDP LAN)" -Direction Inbound -Action Allow -Protocol UDP -LocalPort 50000-50031 -RemoteAddress LocalSubnet -Profile Private

    # Remove later
    Remove-NetFirewallRule -DisplayName "GHostDMI Signaling (TCP LAN)","GHostDMI WebRTC Media (UDP LAN)"
    ```

## Live Telemetry (`GET /metrics`)

Query JSON telemetry while streaming (pass `?token=<token>` from non-loopback hosts when auth is enabled):

```bash
curl -s http://127.0.0.1:8080/metrics
```

Reported fields include:

- Stage timings: `capture_ms_{p50,p95,p99}`, `encode_ms_{p50,p95,p99}`, `packetize_ms_{p50,p95,p99}`
- Counters & rates: frame/drop counts, bitrate bounds and current value, `pli_count`, `idr_count`, `encoder_reinit_count`, `session_reconnect_count`
- Active pipeline state: `active_encoder`, `profile_level_id`, `capture_mode`, `zero_copy_active`, `zero_copy_frames`, `shm_fallback_frames`
- Transport health: `rtcp_rtt_ms`, `rtcp_packet_loss_pct`

`GET /health` returns a lightweight liveness check.

## CLI Reference

```text
Usage: ghostdmi [options]
  --ui                        Launch local Host Control UI (127.0.0.1 only; default when no args)
  --ui-port <port>            Control UI port (default: 18080, 0 = ephemeral)
  --no-open-browser           Do not auto-open the Control UI in a browser
  --auto-start                Start streaming immediately when --ui opens
  --synthetic                 Stream synthetic 1080p60 NV12 + 440 Hz stereo audio
  --force-shm                 Force MemFd/SHM or CPU NV12 staging fallback
  --portal-token-path <path>  Override XDG ScreenCast restore_token path (Linux)
  --display <id>              Target display output ID/name (Windows DXGI)
  --audio-target <node>       Override PipeWire node or WASAPI render device
  --no-audio                  Disable desktop audio capture (video-only)
  --web-dir <path>            Static web client directory (default: web)
  --bind <ip>                 Bind address (default: 0.0.0.0)
  --http-port <port>          HTTP/WS port (default: 8080, 0 = ephemeral)
  --https-port <port>         HTTPS/WSS port (default: 8443, 0 = ephemeral)
  --rtc-port-begin <port>     WebRTC UDP port range start (default: 50000)
  --rtc-port-end <port>       WebRTC UDP port range end (default: 50031)
  --profile <id>              auto | 64002a | 4d002a | 42e02a | 42e028 (default: auto)
  --encoder <name>            auto | nvenc | vaapi | amf | qsv | libx264 (default: auto)
  --width <px>                Video width (default: 1920)
  --height <px>               Video height (default: 1080)
  --fps <fps>                 Target frame rate (default: 60)
  --bitrate-kbps <kbps>       Target CBR video bitrate (default: 18000)
  --no-tls                    Disable HTTPS/WSS listener
  --no-http                   Disable plain HTTP/WS listener
  --lan-only                  Restrict peers to RFC1918 + loopback (default: on)
  --allow-non-lan             Disable LAN-only peer IP filter
  --auth-token <token>        Set fixed viewer pairing token (default: random per run)
  --no-auth                   Disable viewer pairing token requirement (not recommended)
  --allow-takeover            Allow a new viewer to disconnect an active viewer
  --duration-sec <sec>        Optional auto-exit duration (0 = run until signal)
  --help                      Show this help message
```
