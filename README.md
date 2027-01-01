# LLGSS — Low-Latency Game Streaming Service

[![CI](https://github.com/Sathyanarayanaa-T/LLGSS/actions/workflows/ci.yml/badge.svg)](https://github.com/Sathyanarayanaa-T/LLGSS/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/Sathyanarayanaa-T/LLGSS)](https://github.com/Sathyanarayanaa-T/LLGSS/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20Windows-lightgrey.svg)](#quick-start-prebuilt-releases)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)](CMakeLists.txt)

A lean, self-hosted **C++20** game streaming daemon that captures desktop video (**1080p @ 60 FPS**) and system audio (**48 kHz stereo**) on Linux or Windows and streams over LAN to an **LG webOS TV browser** (or any modern desktop browser) via **WebRTC** with a target glass-to-glass latency of **under 40 ms**.

Native binaries only — no Docker, no GStreamer, no monolithic `libwebrtc`, and no hard-linked proprietary GPU libraries (`libcuda` / `libnvidia-encode` / `libnvcuvid`).

## Contents

- [Quick Start (Prebuilt Releases)](#quick-start-prebuilt-releases)
  - [Linux (AppImage)](#linux-appimage)
  - [Windows (Portable ZIP)](#windows-portable-zip)
- [Connect from Your TV or Browser](#connect-from-your-tv-or-browser)
- [Build from Source](#build-from-source)
  - [Linux](#linux-build-from-source)
  - [Windows](#windows-build-from-source)
- [Running from a Source Build](#running-from-a-source-build)
- [Linux Flatpak (Alternative)](#linux-flatpak-alternative)
- [CLI Reference](#cli-reference)
- [Security Model](#security-model)
- [Testing & Verification](#testing--verification)
- [Packaging & Release Pipeline](#packaging--release-pipeline)
- [Architecture & Latency Budget](#architecture--latency-budget)
- [Troubleshooting](#troubleshooting)
- [Contributing](#contributing)
- [License & Documentation](#license--documentation)

## Quick Start (Prebuilt Releases)

Download the latest release from **[GitHub Releases](https://github.com/Sathyanarayanaa-T/LLGSS/releases/latest)**. Launching `llgss` (or `llgss.exe`) with **no arguments** opens the local **Host Control UI** at `http://127.0.0.1:18080/` in your default browser.

### Linux (AppImage)

1. Download `llgss-0.1.0-x86_64.AppImage` and `SHA256SUMS.txt` into `~/Applications`:

```bash
mkdir -p ~/Applications && cd ~/Applications
curl -fSLO https://github.com/Sathyanarayanaa-T/LLGSS/releases/download/v0.1.0/llgss-0.1.0-x86_64.AppImage
curl -fSLO https://github.com/Sathyanarayanaa-T/LLGSS/releases/download/v0.1.0/SHA256SUMS.txt
sha256sum -c --ignore-missing SHA256SUMS.txt
chmod +x llgss-0.1.0-x86_64.AppImage
```

*(If you have the GitHub CLI installed, you can substitute `gh release download v0.1.0 -R Sathyanarayanaa-T/LLGSS -p "llgss-0.1.0-x86_64.AppImage" -p "SHA256SUMS.txt"`.)*

2. Launch the Host Control UI:

```bash
./llgss-0.1.0-x86_64.AppImage
```

**Distros without `fuse2` (including Arch / CachyOS):** AppImage runtime mounting requires `libfuse.so.2`. Either run directly without installing anything extra:

```bash
./llgss-0.1.0-x86_64.AppImage --appimage-extract-and-run
```

or install `fuse2` so direct execution and double-clicking work:

```bash
# Arch / CachyOS
sudo pacman -S fuse2
```

*(The AppImage bundles FFmpeg, Opus, and OpenSSL while keeping host GPU/driver libraries from your OS so `h264_nvenc` and `h264_vaapi` use your native drivers. Release AppImages are built on Ubuntu 24.04 (`GLIBC_2.38+`).)*

3. **(Optional) Add an application launcher entry:**

```bash
mkdir -p ~/.local/share/applications ~/.local/share/icons/hicolor/scalable/apps
cat > ~/.local/share/applications/llgss.desktop <<EOF
[Desktop Entry]
Type=Application
Name=LLGSS
GenericName=Low-Latency Game Streaming Service
Comment=Self-hosted WebRTC desktop streamer for LG webOS and browsers
Exec=$HOME/Applications/llgss-0.1.0-x86_64.AppImage --ui
Icon=llgss
Terminal=false
Categories=AudioVideo;Network;Utility;
Keywords=webrtc;stream;game;screen;cast;
EOF
update-desktop-database ~/.local/share/applications 2>/dev/null || true
```

Add `--appimage-extract-and-run` before `--ui` in `Exec=` if `fuse2` is not installed. You can also copy [packaging/linux/llgss.svg](packaging/linux/llgss.svg) to `~/.local/share/icons/hicolor/scalable/apps/llgss.svg` for the icon, or manage updates with tools like Gear Lever.

To stop LLGSS cleanly when launched without a terminal, run `pkill -TERM llgss`.

**Linux firewall:** When `ufw` is active, open the **Firewall & LAN Access** card inside the Host Control UI to add temporary `LLGSS-MANAGED` LAN-only rules via your desktop `pkexec` password prompt (removed automatically on Stop/exit). The daemon never runs as root.

### Windows (Portable ZIP)

**Prerequisite:** Install the **[Microsoft Visual C++ 2015–2022 Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe)** if it is not already present on your PC. All other runtime DLLs (FFmpeg, Opus, OpenSSL) are bundled inside the ZIP; NVIDIA/AMD/Intel driver DLLs are loaded dynamically from Windows.

1. Download `llgss-0.1.0-windows-x64.zip` and `SHA256SUMS.txt` from [GitHub Releases](https://github.com/Sathyanarayanaa-T/LLGSS/releases/latest).
2. *(Recommended)* Verify the SHA-256 checksum in PowerShell:

```powershell
Get-FileHash .\llgss-0.1.0-windows-x64.zip -Algorithm SHA256
Select-String "llgss-0.1.0-windows-x64.zip" .\SHA256SUMS.txt
```

3. Right-click the ZIP and choose **Extract All...** (for example, to `C:\Apps\LLGSS`).
4. Double-click **`llgss.exe`**. It launches the Host Control UI at `http://127.0.0.1:18080/` in your default browser (a console window remains open for logs while streaming).
5. **(Optional) Add Start Menu and Desktop shortcuts:** Right-click `Install-Shortcut.ps1` in the extracted folder and choose **Run with PowerShell** (or run from PowerShell):

```powershell
# Start Menu shortcut
powershell -ExecutionPolicy Bypass -File .\Install-Shortcut.ps1

# Start Menu + Desktop shortcut
powershell -ExecutionPolicy Bypass -File .\Install-Shortcut.ps1 -Desktop
```

6. **Windows Firewall:** Use the **Firewall & LAN Access** card in the Host Control UI to open LAN-only rules via the native Windows **UAC** prompt (or copy the provided PowerShell command). If your Wi-Fi network profile is set to **Public** instead of **Private**, Windows may still block inbound connections until you switch it to **Private** in Windows Network Settings.

## Connect from Your TV or Browser

1. In the Host Control UI, pick your capture display/options and click **Start Streaming** (on Linux, approve the XDG ScreenCast portal prompt; a `restore_token` is saved atomically to `~/.local/state/llgss/portal_token` with `0600` permissions).
2. Copy one of the displayed **`https://...`** URLs (recommended for LG webOS; accept the self-signed certificate prompt once) or **`http://...`** URLs. LLGSS filters out loopback/tunnel/VPN adapters (such as VMware, VirtualBox, Hyper-V, WSL, Tailscale, ZeroTier, WireGuard) and displays at most 2 real LAN/Wi-Fi IPs (Ethernet first, then Wi-Fi).
3. If pairing-token auth is enabled (default), use the URL containing `?token=...` or paste the pairing token into the viewer prompt.
4. On an LG TV, enable **Game Mode** for the lowest display scanout latency.

**Viewer controls:**
- **`m` key** (or HUD button): toggle the live stats overlay (WS/ICE state, resolution, FPS, jitter-buffer delay, decoded frames, audio state, negotiated H.264 profile, and `/metrics`).
- **Unmute / `Space` / `Enter`:** unlock autoplay audio if paused by the browser.
- **Keyframe button:** manually request an immediate IDR keyframe.

## Build from Source

`libdatachannel` (`v0.25.0`, bundled `libjuice`/`libsrtp`/`usrsctp`/`plog`) and GoogleTest (`v1.18.0`) are fetched automatically via CMake `FetchContent` on the first configure (requires internet access).

### Linux Build from Source

**Required tools and libraries:**
- CMake >= 3.24, Ninja, `pkg-config`, C++20 compiler (`g++` or `clang++`), Git, OpenSSL
- FFmpeg (`libavcodec`, `libavutil`, `libswscale`, `libswresample`)
- `libopus` (`opus`), `libpipewire-0.3`, `libspa-0.2`, `libsystemd` (`sd-bus`), `libdrm`
- Optional: `binutils` (`readelf` for linkage audits), `pactl` (PipeWire audio loopback test), `python3` + `playwright` (Chromium E2E tests; e.g. `sudo pacman -S python-playwright && playwright install chromium`), `tectonic` (rebuilding doc PDFs)

**Install dependencies:**

```bash
# Arch / CachyOS
sudo pacman -S --needed base-devel cmake ninja pkgconf git openssl ffmpeg opus pipewire libdrm systemd binutils

# Fedora
sudo dnf install -y gcc-c++ cmake ninja-build pkgconf-pkg-config git openssl-devel ffmpeg-free-devel opus-devel pipewire-devel libdrm-devel systemd-devel binutils

# Ubuntu / Debian
sudo apt update && sudo apt install -y build-essential cmake ninja-build pkg-config git libssl-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev libopus-dev libpipewire-0.3-dev libspa-0.2-dev libdrm-dev libsystemd-dev binutils
```

**Clone and build:**

```bash
git clone https://github.com/Sathyanarayanaa-T/LLGSS.git
cd LLGSS

cmake --preset linux-release
cmake --build --preset linux-release
```

*(Optional) Install into a self-contained prefix (`<prefix>/bin/llgss` + `<prefix>/share/llgss/web/` + firewall scripts + docs):*

```bash
cmake --install build/linux-release --prefix ~/.local --component llgss
```

### Windows Build from Source

**Required tools and libraries (Windows 10 / 11):**
- **Visual Studio 2022** (or Build Tools) with **Desktop development with C++** (MSVC v143+, Windows 10/11 SDK)
- **CMake** >= 3.24, **Ninja**, and **Git**
- **FFmpeg** (`libavcodec`, `libavutil`, `libswscale`, `libswresample`), **libopus**, and **OpenSSL** (recommended via `vcpkg`)
- System libraries linked automatically: `d3d11`, `dxgi`, `ole32`, `propsys`, `avrt`, `uuid`, `ws2_32`, `iphlpapi`

**Install dependencies via `vcpkg` (PowerShell):**

```powershell
# 1. Install build tools if missing
winget install --id Kitware.CMake -e
winget install --id Ninja-build.Ninja -e
winget install --id Git.Git -e

# 2. Bootstrap vcpkg and install media/TLS deps (x64-windows)
git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
C:\vcpkg\vcpkg.exe install ffmpeg[x264,nvcodec]:x64-windows opus:x64-windows openssl:x64-windows pkgconf:x64-windows
```

*(Alternatively, provide prebuilt archives and set `FFMPEG_ROOT`, `OPUS_ROOT`, and `OPENSSL_ROOT_DIR` before configuring.)*

**Clone and build (Developer PowerShell for VS 2022):**

```powershell
git clone https://github.com/Sathyanarayanaa-T/LLGSS.git
cd LLGSS

cmake --preset windows-msvc-release -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build --preset windows-msvc-release
```

If Windows reports missing DLLs at runtime when launching straight from `build\windows-msvc-release\`, prepend the `vcpkg` `bin` folder to `PATH`:

```powershell
$env:PATH = "C:\vcpkg\installed\x64-windows\bin;$env:PATH"
```

**Available CMake presets ([CMakePresets.json](CMakePresets.json)):**

| Preset | Purpose |
| --- | --- |
| `linux-release` | Optimized Linux streaming binary + HIL benchmark tests |
| `linux-debug` | Debug build for unit, integration, and E2E tests |
| `linux-asan` | Debug build with AddressSanitizer + UBSan + leak detection |
| `linux-tsan` | Debug build with ThreadSanitizer ([cmake/tsan_suppressions.txt](cmake/tsan_suppressions.txt)) |
| `windows-msvc-release` | Optimized Windows streaming binary + DXGI/WASAPI HIL test |
| `windows-msvc-debug` | Debug Windows build for unit and integration tests |

## Running from a Source Build

### Host Control UI (Recommended)

Both Linux and Windows launch the loopback-only (`127.0.0.1`) Host Control UI when started with zero arguments or `--ui`:

```bash
# Linux
./build/linux-release/llgss
```

```powershell
# Windows (from repository root so web/ resolves automatically)
.\build\windows-msvc-release\llgss.exe
```

### Headless / CLI Mode (Linux)

```bash
# With ufw active: adds temporary LAN-only LLGSS-MANAGED rules, runs unprivileged, cleans up on exit
./scripts/linux/run-with-firewall.sh -- \
  ./build/linux-release/llgss --profile auto

# Non-RFC1918 local Wi-Fi/campus subnet (/16-/32; still rejects 0.0.0.0/0 and /8)
./scripts/linux/run-with-firewall.sh -- \
  ./build/linux-release/llgss --allow-non-lan --profile auto

# Explicit subnet(s)
./scripts/linux/run-with-firewall.sh --subnet 192.168.1.0/24 -- \
  ./build/linux-release/llgss --profile auto

# Without ufw (or when ports are already allowed on LAN)
./build/linux-release/llgss --profile auto

# Synthetic 1080p60 NV12 test pattern + 440 Hz stereo audio (no display/portal needed)
./build/linux-release/llgss --synthetic --bind 127.0.0.1 --profile auto
```

See [scripts/linux/llgss.service.example](scripts/linux/llgss.service.example) for an example systemd user unit.

### Headless / CLI Mode (Windows)

```powershell
# Default: primary monitor, DXGI zero-copy D3D11 + WASAPI loopback audio
.\build\windows-msvc-release\llgss.exe --profile auto

# Specific monitor ID or friendly name
.\build\windows-msvc-release\llgss.exe --display "\\.\DISPLAY2" --profile auto

# Force CPU NV12 staging fallback
.\build\windows-msvc-release\llgss.exe --force-shm --profile auto

# Override WASAPI render device or disable audio
.\build\windows-msvc-release\llgss.exe --audio-target "Headphones" --profile auto
.\build\windows-msvc-release\llgss.exe --no-audio --profile auto

# Synthetic test pattern (no display required)
.\build\windows-msvc-release\llgss.exe --synthetic --bind 127.0.0.1 --profile auto
```

**Manual Windows Defender Firewall rules (elevated PowerShell):**

```powershell
New-NetFirewallRule -DisplayName "LLGSS Signaling (TCP LAN)" -Direction Inbound -Action Allow -Protocol TCP -LocalPort 8080,8443 -RemoteAddress LocalSubnet -Profile Private
New-NetFirewallRule -DisplayName "LLGSS WebRTC Media (UDP LAN)" -Direction Inbound -Action Allow -Protocol UDP -LocalPort 50000-50031 -RemoteAddress LocalSubnet -Profile Private

# Remove later
Remove-NetFirewallRule -DisplayName "LLGSS Signaling (TCP LAN)","LLGSS WebRTC Media (UDP LAN)"
```

### Live Telemetry (`GET /metrics`)

Query JSON telemetry while streaming (pass `?token=<token>` from non-loopback hosts when auth is enabled):

```bash
curl -s http://127.0.0.1:8080/metrics
```

Reports `capture_ms_{p50,p95,p99}`, `encode_ms_{p50,p95,p99}`, `packetize_ms_{p50,p95,p99}`, frame/drop counts, bitrate bounds/current value, `active_encoder`, `profile_level_id`, `capture_mode`, `zero_copy_active`/`zero_copy_frames`/`shm_fallback_frames`, `pli_count`, `idr_count`, `encoder_reinit_count`, `session_reconnect_count`, `rtcp_rtt_ms`, and `rtcp_packet_loss_pct`. `GET /health` returns a lightweight liveness check.

## Linux Flatpak (Alternative)

The least-privilege manifest at [packaging/linux/io.github.llgss.LLGSS.yml](packaging/linux/io.github.llgss.LLGSS.yml) requests only `--share=network`, `--socket=wayland`, `--filesystem=xdg-run/pipewire-0`, `--talk-name=org.freedesktop.portal.Desktop`, and `--device=dri` (no root, no `--filesystem=host`).

```bash
flatpak-builder --user --install --force-clean build/flatpak packaging/linux/io.github.llgss.LLGSS.yml
flatpak run io.github.llgss.LLGSS --ui
```

Building the Flatpak requires network access to download `org.freedesktop.Platform` / `org.freedesktop.Sdk` `24.08`, `org.freedesktop.Platform.ffmpeg-full`, and CMake `FetchContent` sources.

## CLI Reference

```text
Usage: llgss [options]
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

## Security Model

- **Unprivileged daemon:** Never invokes `sudo`. Firewall changes use `pkexec` (Linux `ufw`) or UAC (Windows `netsh`) only when requested.
- **LAN-only by default:** `--lan-only` restricts signaling peers, ICE candidates, and firewall rules to RFC1918 private subnets + loopback. Non-RFC1918 local subnets (`/16`–`/32`) require explicit opt-in (`--allow-non-lan`), and wildcards (`0.0.0.0/0`, `/8`) are rejected by `llgss-firewall.sh`.
- **Viewer authentication:** Generates a random per-run pairing token required on `/ws` and non-loopback `/metrics` (override with `--auth-token` or opt out with `--no-auth`).
- **Browser defenses:** WebSocket `Origin == Host` validation blocks cross-site WebSocket hijacking (CSWSH); active-session takeover returns `409` unless `--allow-takeover` is enabled.
- **Loopback Control UI:** Binds strictly to `127.0.0.1` with a strict CSP (`style-src 'self'`) and per-session CSRF token (`X-LLGSS-Token`).
- **Zero proprietary linkage:** `cmake/CheckNoProprietaryLinkage.cmake` runs `readelf -d` in tests, CI, and packaging to guarantee `libcuda`, `libnvidia-encode`, and `libnvcuvid` are never hard-linked. Windows packaging similarly refuses `nvcuda.dll`, `nvEncodeAPI*.dll`, and `nvcuvid.dll`.

## Testing & Verification

LLGSS ships a 5-tier CTest pyramid (`unit`, `sanitizer`, `integration`, `hil`, `e2e`):

### Linux

```bash
# Unit + Integration + proprietary GPU linkage audits + firewall script checks
cmake --preset linux-debug && cmake --build --preset linux-debug
ctest --preset linux-debug -L "unit|integration" --output-on-failure

# AddressSanitizer + UBSan + leak detection
cmake --preset linux-asan && cmake --build --preset linux-asan
ctest --preset linux-asan -L "unit|sanitizer" --output-on-failure

# ThreadSanitizer
cmake --preset linux-tsan && cmake --build --preset linux-tsan
ctest --preset linux-tsan -L "unit|sanitizer" --output-on-failure

# Headless Chromium E2E (viewer + Control UI) + /metrics smoke
ctest --preset linux-debug -L "e2e" --output-on-failure

# Hardware-in-the-Loop (live GPU encode <= 6.0 ms p95 + live Wayland/PipeWire capture)
ctest --preset linux-release -L "hil" --output-on-failure
```

### Windows (Developer PowerShell for VS 2022)

```powershell
cmake --preset windows-msvc-debug -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug -L "unit|integration" --output-on-failure

cmake --preset windows-msvc-release -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build --preset windows-msvc-release
ctest --preset windows-msvc-release -L "hil" --output-on-failure
```

### Latency Benchmark & 30-Minute Soak

```bash
# Managed synthetic soak (launches llgss --synthetic + Playwright Chromium)
python3 tests/e2e/benchmark_latency.py \
  --binary ./build/linux-release/llgss \
  --web-dir ./web \
  --no-auth \
  --duration-sec 1800 \
  --require-browser \
  --report-json /tmp/llgss_soak_report.json

# Attach to an already-running daemon
python3 tests/e2e/benchmark_latency.py \
  --url http://127.0.0.1:8080 \
  --pid $(pgrep -x llgss) \
  --duration-sec 1800 \
  --report-json /tmp/llgss_live_soak_report.json
```

**Expected test notes:**
- `llgss_pipewire_audio_loopback`, `llgss_linux_capture_hil`, and `llgss_windows_capture_hil` skip cleanly (exit `77`) in headless environments without a live desktop/audio session.
- `llgss_e2e_webrtc` and `llgss_e2e_control_ui` skip cleanly (exit `77`) when Python `playwright` is not installed.
- Under `linux-tsan` with OpenSSL 4.x (`libcrypto.so.4`), `WebRtcLoopbackTest` and `Phase5FaultInjectionTest` may report upstream races in uninstrumented OpenSSL/bundled `usrsctp`; Ubuntu 24.04 CI (OpenSSL 3.0) runs cleanly with zero races in LLGSS code.

## Packaging & Release Pipeline

### Build Packages Locally

```bash
# Linux: stage AppDir and run readelf linkage audit
./packaging/linux/build-appimage.sh --build-dir build/linux-release --skip-build --stage-only

# Linux: build AppImage + .sha256 (requires linuxdeploy or appimagetool on PATH)
./packaging/linux/build-appimage.sh --build-dir build/linux-release --skip-build
```

```powershell
# Windows: build portable ZIP + .sha256 (includes Install-Shortcut.ps1)
powershell -ExecutionPolicy Bypass -File .\packaging\windows\package-windows.ps1 `
  -BuildDir .\build\windows-msvc-release `
  -DllDir C:\vcpkg\installed\x64-windows\bin `
  -OutDir .\dist
```

### GitHub Actions Workflows

- **CI ([.github/workflows/ci.yml](.github/workflows/ci.yml)):** Runs on every push to `master` and pull request — `firewall-script-check`, `linux-debug` (unit/integration/E2E/linkage audit), `linux-asan`, `linux-tsan`, `linux-release-stage` (install + `AppDir --stage-only` + `/tmp` smoke test), and `windows-msvc` (Debug tests + Release portable ZIP artifact).
- **Releases ([.github/workflows/release.yml](.github/workflows/release.yml)):** Triggered by pushing a `v*` tag (or manual `workflow_dispatch` with optional `dry_run=true`). Builds `llgss-<version>-x86_64.AppImage` (`linuxdeploy`), `llgss-<version>-windows-x64.zip`, and unified `SHA256SUMS.txt`.

## Architecture & Latency Budget

| Layer | Linux | Windows |
| --- | --- | --- |
| **Video Capture** | XDG Desktop Portal + PipeWire (`DMA-BUF` / `SHM`) | DXGI Desktop Duplication (`ID3D11Texture2D` / CPU `NV12`) |
| **Audio Capture** | PipeWire monitor sink (48 kHz stereo PCM) | WASAPI Loopback (44.1/48/96 kHz → 48 kHz stereo PCM) |
| **Video Encode** | FFmpeg: `h264_nvenc` / `h264_vaapi` / `libx264` | FFmpeg: `h264_nvenc` / `h264_amf` / `h264_qsv` / `libx264` |
| **Audio Encode** | `libopus` (48 kHz stereo, 128 kbps, 10 ms) | `libopus` (48 kHz stereo, 128 kbps, 10 ms) |
| **Transport** | `libdatachannel` (WebRTC UDP/SRTP) + HTTP/WS/HTTPS/WSS | `libdatachannel` (WebRTC UDP/SRTP) + HTTP/WS/HTTPS/WSS |
| **Client / UI** | Vanilla HTML5/JS viewer + loopback Host Control UI | Vanilla HTML5/JS viewer + loopback Host Control UI |

| Pipeline Stage | Target Budget | Measured (Linux, `h264_nvenc`) | Notes |
| --- | --- | --- | --- |
| Frame Capture + Vsync Wait | 1.0 – 2.0 ms | Unisolated (~16.7 ms wall) | PipeWire `AcquireFrame` wall time currently includes vsync wait |
| Color Conversion (RGB → NV12) | 0.5 – 1.5 ms | CPU path (SHM) | NVIDIA/SHM fallback converts on CPU (no CUDA kernel path) |
| Hardware Video Encode (1080p60) | 3.0 – 6.0 ms | 3.08 / 3.47 / 3.57 ms (p50/p95/p99) | Standalone HIL; ~9–12 ms under SHM + co-located browser decode |
| RTP Packetization & LAN Transit | 1.0 – 3.0 ms | Sub-ms pkt; RTT varies | Wired Ethernet preferred; Wi-Fi contention adds jitter |
| LG webOS Jitter Buffer + HW Decode | 10.0 – 16.0 ms | TV-dependent | Client requests `playoutDelayHint=0` / `jitterBufferTarget=0` |
| TV Display Scanout (Game Mode) | 8.0 – 12.0 ms | Not isolated | Panel/Game Mode dependent |
| **Total Glass-to-Glass Latency** | **23.5 – 40.5 ms** | **~100 – 150 ms observed** | Gap reflects CPU SHM path, pacing, TV buffering, Wi-Fi, scanout |

### Current Release Status (`v0.1.0`)

- **Linux:** End-to-end streaming, Host Control UI, `ufw` `pkexec` integration, and cross-distro CI AppImage Playwright E2E verified.
- **Windows:** CI MSVC Debug tests + Release portable ZIP build pass. Runtime tested on Windows 10/11 (with PR #9 fixing host H.264 profile override, `Stop()` race, `EAGAIN` fallback spam, virtual/VPN adapter filtering, zero-arg `--ui`, and UAC firewall prompts).
- **Still pending broader validation:** clean Ubuntu/Fedora desktop AppImage GUI smoke, online Flatpak build, and live Windows `v0.1.0` HIL / LG webOS TV re-verification.
- **Deferred to v2 (hooks kept):** virtual extended display (`DisplayTarget`) and remote input injection (`llgss-input` WebRTC DataChannel).

### Repository Layout

```text
LLGSS/
├── CMakeLists.txt
├── CMakePresets.json              # linux-{debug,asan,tsan,release}, windows-msvc-*
├── cmake/                         # Linkage audit script & narrow TSan suppressions
├── packaging/
│   ├── linux/                     # AppImage builder, AppRun, .desktop, SVG icon, Flatpak manifest
│   └── windows/                   # Portable ZIP packager + Install-Shortcut.ps1
├── .github/workflows/             # CI matrix (ci.yml) & tag release pipeline (release.yml)
├── src/
│   ├── core/                      # Clock, interfaces, SPSC buffer, histograms, telemetry, bitrate SM, coordinator
│   ├── codec/                     # HardwareProber, FFmpegVideoEncoder, OpusAudioEncoder, H.264 Annex-B
│   ├── net/                       # WebRtcTransport, split signaling_{socket,http,server}, control_{protocol,server}, TLS
│   ├── platform/
│   │   ├── linux/                 # UniqueFd, SPA parser, token store, DMA-BUF fallback, firewall_manager, Portal/PipeWire
│   │   └── windows/               # OS-agnostic display selector, cursor compositor, recovery SM, WASAPI resampler + DXGI/WASAPI
│   └── main.cpp                   # CLI & zero-arg Host Control UI entry point
├── web/                           # Viewer (index.html, app.js) + Host Control UI (control.*)
├── scripts/linux/                 # Unprivileged-daemon ufw wrappers & systemd user unit example
├── spikes/webos_webrtc_probe/     # Phase 0 standalone LG webOS WebRTC validation spike
├── tests/                         # fakes/, unit/, integration/, e2e/
└── documentations/                # HLD, phased execution plan, testing architecture (.tex + .pdf)
```

## Troubleshooting

- **AppImage fails with `libfuse.so.2: cannot open shared object file`:** Run with `--appimage-extract-and-run` or install `fuse2` (`sudo pacman -S fuse2` on Arch/CachyOS).
- **Windows fails to launch with missing `VCRUNTIME140.dll` / `MSVCP140.dll`:** Install the [Microsoft Visual C++ 2015–2022 Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- **LG webOS shows `profile-level-id=64001f` (or `4d001f`) under `auto`:** Expected under `level-asymmetry-allowed=1` — the TV advertises L3.1 as its send cap. If Main/High fails to decode on your specific TV firmware, select **Baseline L4.2 (`42e02a`)** in the Control UI or pass `--profile 42e02a`.
- **Windows dual-GPU laptop (AMD/Intel iGPU + NVIDIA dGPU):** `FFmpegVideoEncoder` checks adapter PCI vendor ID before invoking `AV_HWDEVICE_TYPE_D3D11VA` and switches cleanly to CPU NV12 staging (`--force-shm` forces CPU staging from frame 1).
- **Non-RFC1918 LAN/hotspot IP blocked:** `--lan-only` allows loopback and RFC1918 ranges (`10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16`) by default. Uncheck **Restrict to Home Network** in the Control UI (or pass `--allow-non-lan`) on other local subnets (`/16`–`/32`).
- **Windows cursor / desktop updates:** `DxgiVideoCapture` composites hardware cursors (`COLOR`, `MASKED_COLOR`, `MONOCHROME`) and caches desktop frames for mouse-only updates.
- **Black screen or `0 fps` on Wayland:** Check `[llgss][pw-video]` logs for format/modifier negotiation and verify an active monitor/window was selected in the portal prompt.
- **DMA-BUF vs SHM on NVIDIA:** Direct `AV_PIX_FMT_DRM_PRIME` zero-copy targets `h264_vaapi` (AMD/Intel/Mesa). On proprietary NVIDIA (`h264_nvenc`) or `libx264`, LLGSS falls back to `MemFd`/SHM → `NV12` without hard-linking `libcuda`.
- **High latency on Wi-Fi:** Lower bitrate (e.g. `10000` kbps) and inspect `jb XXms` in the viewer HUD (`m` key).
- **Stale Linux firewall rules after a hard kill:** Run `sudo ./scripts/linux/llgss-firewall.sh down` (only removes `LLGSS-MANAGED` rules). Confirm empty output with `sudo ./scripts/linux/llgss-firewall.sh status`.

## Contributing

Contributions and bug reports are welcome. Before opening a pull request:

1. Create a focused branch off `master` and keep OS-specific headers inside `src/platform/`.
2. Maintain >80% shared code in `src/core/`, `src/codec/`, and `src/net/`.
3. Never hard-link `libcuda`, `libnvidia-encode`, or `libnvcuvid`, never run `sudo` inside the daemon, and never commit personal paths, secrets, or LAN IPs.
4. Run the relevant local CTest gates (`linux-debug -L "unit|integration"`, `linux-asan`, `linux-tsan`, and `linux-debug -L "e2e"`) — GitHub Actions verifies Linux and Windows builds on every PR.
5. Update `documentations/*.tex` and rebuild PDFs with `python3 documentations/code/tex_to_pdf.py` if architecture or design docs change.

## License & Documentation

Licensed under the **MIT License** — see [LICENSE](LICENSE).

- High-Level Design: [documentations/HLD.pdf](documentations/HLD.pdf) ([source](documentations/HLD.tex))
- Phased Execution Plan: [documentations/llgss_phased_execution_plan.pdf](documentations/llgss_phased_execution_plan.pdf) ([source](documentations/llgss_phased_execution_plan.tex))
- Testing & Verification Architecture: [documentations/llgss_testing_verification_architecture.pdf](documentations/llgss_testing_verification_architecture.pdf) ([source](documentations/llgss_testing_verification_architecture.tex))
