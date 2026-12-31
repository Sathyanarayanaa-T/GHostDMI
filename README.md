# LLGSS — Low-Latency Game Streaming Service

A lean, self-hosted **C++20** game streaming daemon that captures desktop video (**1080p @ 60 FPS**) and system audio (**48 kHz stereo**) on a Linux or Windows gaming PC and streams them over LAN to an **LG webOS TV browser** (or any modern desktop browser) via **WebRTC** with a target glass-to-glass latency of **under 40 ms**.

No Docker, no GStreamer, no monolithic `libwebrtc`, and no hard-linked proprietary GPU libraries (`libcuda` / `libnvidia-encode` / `libnvcuvid`).

## Current Status

Linux end-to-end streaming works today (video, desktop audio, A/V sync, telemetry, and auto-reconnect), verified against desktop browsers and an LG webOS TV browser. The Phase 6 Windows capture adapter (DXGI + WASAPI + D3D11 zero-copy encode seam) is implemented and passes all Linux unit/sanitizer/E2E/HIL gates; Windows MSVC compilation and live HIL verification are pending on a physical Windows 10/11 host.

| Phase | Milestone | Status |
| --- | --- | --- |
| Phase 0 | LG webOS WebRTC spike, CMake/CTest skeleton, linkage audit | Done |
| Phase 1 | Core interfaces, monotonic clock, lock-free SPSC ring buffer, 4-thread pipeline, synthetic fakes | Done |
| Phase 2 | `FFmpegVideoEncoder`, `OpusAudioEncoder`, runtime GPU probing (`NVENC` -> `VA-API` -> `libx264`) | Done |
| Phase 3 | `libdatachannel` WebRTC transport, HTTP/HTTPS/WS/WSS signaling server, vanilla HTML5/JS client | Done |
| Phase 4 | Linux capture adapter: XDG Desktop Portal (`sd-bus`) + PipeWire (`DMA-BUF` / `SHM`) video & monitor audio | Done |
| Phase 5 | `/metrics` JSON telemetry endpoint, adaptive bitrate controller, GPU-reset recovery, 30-min soak harness | Done |
| Phase 6 | Windows capture adapter: DXGI Desktop Duplication (`ID3D11Texture2D`) + WASAPI loopback audio | Implemented (Windows MSVC/HIL pending) |
| Phase 7 | Cross-distro packaging (AppImage/Flatpak, Windows ZIP) & GitHub Actions CI matrix | Implemented (external runner/clean-distro smoke pending) |

### What Works Right Now
- Live Wayland desktop/window screen capture via **XDG Desktop Portal (`ScreenCast`)** with atomic `restore_token` persistence (`~/.local/state/llgss/portal_token`, `0600` perms).
- **PipeWire** video capture negotiating `DMA-BUF` zero-copy with modifier discovery (`SPA_POD_PROP_FLAG_DONT_FIXATE`) and automatic fallback to `MemFd`/SHM (`BGRx`/`BGRA`/`RGBx`/`RGBA`/`xRGB`/`ARGB` → BT.709 `NV12`).
- **PipeWire** desktop monitor audio capture at **48 kHz stereo** (`F32`/`S16` → 10 ms `int16_t` PCM blocks with sample-accurate timestamps and burst headroom for 1024–2048 sample quanta) encoded with **Opus** (128 kbps CBR, `OPUS_APPLICATION_RESTRICTED_LOWDELAY`).
- Runtime hardware encoder probing (**`h264_nvenc` → `h264_vaapi` → `libx264`**) with 0 B-frames, `rc-lookahead=0`, single-frame VBV, infinite GOP (IDR on RTCP PLI), and H.264 SPS `profile-level-id` verification.
- Embedded **HTTP/WS (`:8080`)** and self-signed **HTTPS/WSS (`:8443`)** signaling server with LAN-only RFC1918 peer filtering, WebSocket `Origin == Host` CSWSH blocking, per-run **pairing token authentication** (override with `--auth-token`, disable with `--no-auth`), active-session takeover protection (`--allow-takeover` to opt in), and bounded WebRTC UDP port range (`50000–50031`).
- Zero-dependency HTML5/JS **viewer client** (`web/index.html`, `web/app.js`) with full-screen `<video>`, pairing-token prompt overlay (auto-filled when opening tokenized URLs), auto-reconnect, low-latency receiver hints (`playoutDelayHint = 0`, `jitterBufferTarget = 0`), and a toggleable HUD (`m` key).
- Zero-dependency, loopback-only (`127.0.0.1`) **Host Control UI** (`llgss --ui`, `web/control.*`) with Start/Stop streaming, visible copyable pairing token + security toggles, every CLI flag exposed as accessible toggles/inputs, Windows DXGI monitor cards + Linux Wayland portal permission reset, integrated **Firewall & LAN Access** card (`pkexec` on Linux, copyable PowerShell command on Windows), WCAG 2.2 AA pastel styling, inline validation, Undo toast, keyboard shortcuts (`Alt+S`/`Alt+R`), and live latency KPIs.
- Automatic IDR **keyframe recovery** whenever an encoded video packet is evicted from the bounded queue under infinite GOP, plus **truthful `zero_copy_active`** reporting updated directly from actual encoded frame metadata.
- Lightweight **`GET /metrics`** JSON telemetry endpoint on both HTTP and HTTPS listeners backed by bounded lock-free histograms (`p50`/`p95`/`p99` for `capture_ms`, `encode_ms`, `packetize_ms`), drop/PLI/IDR/re-init/reconnect counters, bitrate state, zero-copy counts, and RTCP RTT/packet loss (`GET /health` remains unchanged).
- **Adaptive bitrate controller** with congestion hysteresis wired to RTCP SR/RR feedback and runtime `FFmpegVideoEncoder::SetBitrate()` updates (in-place on `h264_nvenc`, seamless re-open on `libx264`/`h264_vaapi`), plus **automatic encoder re-init** with bounded exponential backoff on fatal encode errors and clean client reconnects without restarting the XDG ScreenCast portal.
- Headless **`--synthetic`** mode (1080p60 NV12 color-bar barcode + 440 Hz stereo sine wave) and an automated latency/soak validator (`tests/e2e/benchmark_latency.py`).
- Zero-privilege **`ufw` firewall wrapper** (`scripts/linux/run-with-firewall.sh`) so the daemon never runs as root.

### Deferred to v2 (Hooks Kept in Place)
- **Virtual Extended Display:** Abstract `DisplayTarget` handle is ready for future virtual monitors (VDD on Windows, compositor virtual outputs / `VKMS` on Linux).
- **Remote Input Injection:** An unordered, unreliable (`maxRetransmits = 0`) WebRTC DataChannel (`llgss-input`) is already negotiated and reserved for future gamepad/keyboard/mouse forwarding.
- **LAN Only:** No STUN/TURN relays are configured when `--lan-only` is active (default).

## Prerequisites

### Linux Dependencies
Required tools & development libraries:
- CMake ≥ 3.24, Ninja, `pkg-config`, C++20 compiler (`g++` or `clang++`), Git, OpenSSL
- FFmpeg (`libavcodec`, `libavutil`, `libswscale`, `libswresample`)
- `libopus` (`opus`)
- `libpipewire-0.3` & `libspa-0.2`
- `libsystemd` (`sd-bus`)
- `libdrm`
- Optional: `readelf` (`binutils`, for linkage audits), `pactl` (for PipeWire null-sink audio loopback test), `python3` + `playwright` (for headless Chromium E2E and browser soak tests; e.g. `sudo pacman -S python-playwright && playwright install chromium` on Arch), `tectonic` (to rebuild documentation PDFs)

`libdatachannel` (`v0.25.0`, bundled `libjuice`/`libsrtp`/`usrsctp`/`plog`) and GoogleTest (`v1.18.0`) are fetched automatically via CMake `FetchContent` on the first configure (requires internet access).

#### Package Install Examples

**Arch / CachyOS:**
```bash
sudo pacman -S --needed base-devel cmake ninja pkgconf git openssl ffmpeg opus pipewire libdrm systemd binutils
```

**Fedora:**
```bash
sudo dnf install -y gcc-c++ cmake ninja-build pkgconf-pkg-config git openssl-devel ffmpeg-free-devel opus-devel pipewire-devel libdrm-devel systemd-devel binutils
```

**Ubuntu / Debian:**
```bash
sudo apt update && sudo apt install -y build-essential cmake ninja-build pkg-config git libssl-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev libopus-dev libpipewire-0.3-dev libspa-0.2-dev libdrm-dev libsystemd-dev binutils
```

### Windows Dependencies (Windows 10 / 11)
Required tools & libraries:
- **Visual Studio 2022** (or Build Tools) with the **Desktop development with C++** workload (MSVC v143+, Windows 10/11 SDK)
- **CMake** >= 3.24, **Ninja**, and **Git** (all included with VS 2022 or installable via `winget`)
- **OpenSSL**, **FFmpeg** (`libavcodec`, `libavutil`, `libswscale`, `libswresample`), and **libopus** (`opus`)
- System libraries linked automatically on Windows: `d3d11`, `dxgi`, `ole32`, `propsys`, `avrt`, `uuid`, `ws2_32`

**Recommended install via `vcpkg` (PowerShell):**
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

Alternatively, install prebuilt FFmpeg / Opus / OpenSSL development archives and set `FFMPEG_ROOT`, `OPUS_ROOT`, and `OPENSSL_ROOT_DIR` in your environment before running CMake.

`libdatachannel` (`v0.25.0`, bundled `libjuice`/`libsrtp`/`usrsctp`/`plog`) and GoogleTest (`v1.18.0`) are fetched automatically via CMake `FetchContent` on the first configure (requires internet access).

## Build

Clone the repository and configure + build with CMake presets:

### Linux
```bash
git clone https://github.com/Sathyanarayanaa-T/LLGSS.git
cd LLGSS

# Optimized release build (recommended for streaming)
cmake --preset linux-release
cmake --build --preset linux-release
```

### Windows (Developer PowerShell for VS 2022)
Open **Developer PowerShell for VS 2022** so `cl.exe` and the Windows SDK are on `PATH`, then configure and build:

```powershell
git clone https://github.com/Sathyanarayanaa-T/LLGSS.git
cd LLGSS

# With vcpkg toolchain (recommended)
cmake --preset windows-msvc-release -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build --preset windows-msvc-release

# Or using manual FFMPEG_ROOT / OPUS_ROOT / OPENSSL_ROOT_DIR
# $env:FFMPEG_ROOT = "C:\deps\ffmpeg"
# $env:OPUS_ROOT = "C:\deps\opus"
# $env:OPENSSL_ROOT_DIR = "C:\deps\openssl"
# cmake --preset windows-msvc-release
# cmake --build --preset windows-msvc-release
```

If Windows reports missing DLLs (`avcodec-*.dll`, `opus.dll`, `libcrypto-*.dll`, etc.) at runtime, add your `vcpkg` `bin` folder to `PATH` (or copy the DLLs next to `build\windows-msvc-release\llgss.exe`):
```powershell
$env:PATH = "C:\vcpkg\installed\x64-windows\bin;$env:PATH"
```

Other available presets in [CMakePresets.json](CMakePresets.json):

| Preset | Purpose |
| --- | --- |
| `linux-release` | Optimized Linux streaming binary + HIL benchmark tests |
| `linux-debug` | Debug build for unit, integration, and E2E tests (includes OS-agnostic Windows helper tests) |
| `linux-asan` | Debug build with AddressSanitizer + UBSan + leak detection |
| `linux-tsan` | Debug build with ThreadSanitizer (`cmake/tsan_suppressions.txt`) |
| `windows-msvc-release` | Optimized Windows streaming binary + DXGI/WASAPI HIL test |
| `windows-msvc-debug` | Debug Windows build for unit and integration tests |

## Running LLGSS (Linux)

### 1. Live Desktop Streaming over LAN (with `ufw`)

If `ufw` is active on your host, use the wrapper script to temporarily add LAN-scoped `LLGSS-MANAGED` rules across **all active Ethernet/LAN and Wi-Fi RFC1918 subnets** on the exact ports `llgss` binds (auto-picking free fallback ports if `8080`/`8443` are busy), run the daemon unprivileged, and remove those rules cleanly on exit (`Ctrl+C`):

```bash
# Auto-detects all active RFC1918 LAN/Wi-Fi subnets and syncs bound ports
./scripts/linux/run-with-firewall.sh -- \
  ./build/linux-release/llgss --profile auto
```

If your Wi-Fi/campus network uses a non-RFC1918 local subnet (`/16`–`/32`, e.g. `172.15.x.x`), opt in explicitly with `--allow-non-lan` (the wrapper forwards `--allow-non-rfc1918` to `llgss-firewall.sh` while still blocking `0.0.0.0/0` and `/8`):
```bash
./scripts/linux/run-with-firewall.sh -- \
  ./build/linux-release/llgss --allow-non-lan --profile auto
```

Or specify one or more subnets explicitly (repeatable for LAN + Wi-Fi):
```bash
./scripts/linux/run-with-firewall.sh --subnet 192.168.1.0/24 -- \
  ./build/linux-release/llgss --profile auto
```

To force the `MemFd`/SHM capture path (skipping DMA-BUF negotiation):
```bash
./scripts/linux/run-with-firewall.sh -- \
  ./build/linux-release/llgss --force-shm --profile auto
```

If you do not use `ufw` (or already allow those ports on your LAN), run the binary directly:
```bash
./build/linux-release/llgss --profile auto
```

### 2. Connect from LG webOS TV (or Any Browser)

1. Copy one of the **`https://...`** (recommended for LG webOS; accept the self-signed certificate prompt once) or **`http://...`** URLs printed by `llgss` on startup. `llgss` automatically lists your reachable LAN/Wi-Fi IPv4 addresses and the exact bound ports (falling back automatically if `8080`/`8443` are busy).
2. Capture and encoding start **on-demand** when a TV/browser connects (idle until then). On Linux, accept the **XDG ScreenCast** share prompt on first launch (a `restore_token` is saved atomically to `~/.local/state/llgss/portal_token`).
3. On an LG TV, enable **Game Mode** for the lowest display scanout latency.

**Browser Client Controls:**
- **`m`** key (or HUD button): toggle the live stats overlay (WS/ICE/connection state, resolution, FPS, jitter-buffer delay, decoded frame count, audio state, negotiated H.264 profile, and host `/metrics` telemetry polled lightly only while visible).
- **Unmute button / `Space` / `Enter`:** unlock autoplay audio if blocked by the browser.
- **Keyframe button:** manually request an immediate IDR keyframe.

### 3. Live Telemetry (`GET /metrics`)

While `llgss` is running, query JSON telemetry directly:
```bash
curl -s http://127.0.0.1:8080/metrics
```
It reports `capture_ms_{p50,p95,p99}`, `encode_ms_{p50,p95,p99}`, `packetize_ms_{p50,p95,p99}`, video/audio frame and drop counts, bitrate bounds/current value, `active_encoder`, `profile_level_id`, `capture_mode`, `zero_copy_active`/`zero_copy_frames`/`shm_fallback_frames`, `pli_count`, `idr_count`, `encoder_reinit_count`, `session_reconnect_count`, `rtcp_rtt_ms`, and `rtcp_packet_loss_pct`.

### 4. Synthetic Test Mode (No Display / Portal Needed)

Stream a deterministic 1080p60 NV12 color-bar test pattern with a 440 Hz stereo sine wave:
```bash
./build/linux-release/llgss --synthetic --bind 127.0.0.1 --profile auto
```
Then open `http://127.0.0.1:8080/` in a local browser.

### 5. Running LLGSS (Windows)

Run from the repository root (so the default `web/` directory resolves automatically) or pass `--web-dir`:

```powershell
# Default: primary monitor, DXGI zero-copy D3D11 + WASAPI loopback audio
.\build\windows-msvc-release\llgss.exe --profile auto

# Target a specific monitor ID or friendly name
.\build\windows-msvc-release\llgss.exe --display "\\.\DISPLAY2" --profile auto

# Force CPU NV12 staging fallback (if zero-copy D3D11 encode is unavailable)
.\build\windows-msvc-release\llgss.exe --force-shm --profile auto

# Override WASAPI render endpoint or disable audio
.\build\windows-msvc-release\llgss.exe --audio-target "Headphones" --profile auto
.\build\windows-msvc-release\llgss.exe --no-audio --profile auto

# Synthetic mode (no physical display required)
.\build\windows-msvc-release\llgss.exe --synthetic --bind 127.0.0.1 --profile auto
```

**Windows Defender Firewall (LAN-only, elevated PowerShell):**
Allow incoming TCP signaling (`8080`, `8443`) and WebRTC UDP media (`50000-50031`) on the local subnet only:
```powershell
New-NetFirewallRule -DisplayName "LLGSS Signaling (TCP LAN)" -Direction Inbound -Action Allow -Protocol TCP -LocalPort 8080,8443 -RemoteAddress LocalSubnet -Profile Private
New-NetFirewallRule -DisplayName "LLGSS WebRTC Media (UDP LAN)" -Direction Inbound -Action Allow -Protocol UDP -LocalPort 50000-50031 -RemoteAddress LocalSubnet -Profile Private
```
To remove those rules later:
```powershell
Remove-NetFirewallRule -DisplayName "LLGSS Signaling (TCP LAN)","LLGSS WebRTC Media (UDP LAN)"
```

Open one of the **`https://...`** or **`http://...`** URLs printed by `llgss.exe` on startup from your LG webOS TV or browser (capture starts on-demand once a peer connects).

### 6. CLI Reference

```text
Usage: llgss [options]
  --ui                        Launch local Host Control UI (127.0.0.1 only)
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

## Testing & Verification

LLGSS uses a 5-tier CTest verification suite (`unit`, `sanitizer`, `integration`, `hil`, `e2e`):

```bash
# 1. Unit + Integration (Debug) + proprietary GPU linkage audits
cmake --preset linux-debug && cmake --build --preset linux-debug
ctest --preset linux-debug -L "unit|integration" --output-on-failure

# 2. AddressSanitizer + UBSan + leak detection
cmake --preset linux-asan && cmake --build --preset linux-asan
ctest --preset linux-asan -L "unit|sanitizer" --output-on-failure

# 3. ThreadSanitizer
cmake --preset linux-tsan && cmake --build --preset linux-tsan
ctest --preset linux-tsan -L "unit|sanitizer" --output-on-failure

# 4. Headless Chromium E2E + /metrics smoke (llgss_e2e_webrtc skips exit 77 without playwright)
ctest --preset linux-debug -L "e2e" --output-on-failure

# 5. Hardware-in-the-Loop (live GPU encode <= 6.0 ms p95 + live Wayland/PipeWire capture)
ctest --preset linux-release -L "hil" --output-on-failure
```

### Windows Verification (Developer PowerShell for VS 2022)

```powershell
# 1. Unit + Integration (Debug)
cmake --preset windows-msvc-debug -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug -L "unit|integration" --output-on-failure

# 2. Hardware-in-the-Loop (live DXGI zero-copy + D3D11 encode <= 6.0 ms p95 + WASAPI loopback)
cmake --preset windows-msvc-release -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build --preset windows-msvc-release
ctest --preset windows-msvc-release -L "hil" --output-on-failure
```

`llgss_windows_capture_hil` skips cleanly (exit `77`) on headless Windows hosts without an active display or audio endpoint. On a physical Windows 10/11 desktop, also verify live game capture recovery across **Alt+Tab**, **UAC prompts**, and **resolution/mode switches**, plus **LG webOS TV** playback parity.

### Latency Benchmark & 30-Minute Soak

`tests/e2e/benchmark_latency.py` polls `/metrics`, tracks daemon `VmRSS`, prints live progress to `stderr` every 5 s (override with `--progress-sec N`), and writes a JSON summary report:

```bash
# Option A: Managed synthetic 30-minute soak (launches llgss --synthetic + Playwright Chromium)
# Do not run at the same time as another llgss instance (both bind UDP 50000-50031).
python3 tests/e2e/benchmark_latency.py \
  --binary ./build/linux-release/llgss \
  --web-dir ./web \
  --duration-sec 1800 \
  --require-browser \
  --report-json /tmp/llgss_soak_report.json

# Option B: Attach to an already-running live desktop/TV streaming daemon
python3 tests/e2e/benchmark_latency.py \
  --url http://127.0.0.1:8080 \
  --pid $(pgrep -x llgss) \
  --duration-sec 1800 \
  --progress-sec 5 \
  --report-json /tmp/llgss_live_soak_report.json
```

**Notes on expected test behavior:**
- `llgss_pipewire_audio_loopback` and `llgss_linux_capture_hil` skip cleanly (exit `77`) in headless environments without a live Wayland/D-Bus/PipeWire session. Run them inside your desktop session to test live capture and verify flat FD counts across 5 start/stop cycles.
- `llgss_e2e_webrtc` skips cleanly (exit `77`) unless Python `playwright` is installed; `llgss_e2e_latency_smoke` runs a fast 5 s `/metrics` + RSS check with `--no-browser`.
- Under `linux-tsan`, `WebRtcLoopbackTest` and `Phase5FaultInjectionTest` may report upstream data races inside uninstrumented OpenSSL 4.x (`libcrypto.so.4`) and bundled `usrsctp`; LLGSS code itself reports zero races.
- All `*_linkage_audit` tests run `readelf -d` to guarantee `libcuda`, `libnvidia-encode`, and `libnvcuvid` are never hard-linked.

## Packaging, Releases & Prebuilt Binaries

All packaged artifacts ship native binaries only (no Docker runtime containers) and never bundle or hard-link `libcuda`, `libnvidia-encode`, or `libnvcuvid`.

### CMake Install (Self-Contained Prefix)

```bash
cmake --build --preset linux-release
cmake --install build/linux-release --prefix /tmp/llgss-stage-test --component llgss
```

On Linux, `llgss` installs to `<prefix>/bin/llgss`, web client assets to `<prefix>/share/llgss/web/`, firewall helpers to `<prefix>/share/llgss/`, and docs to `<prefix>/share/doc/llgss/`. `ResolveDefaultWebDir()` finds `<prefix>/share/llgss/web/` automatically from any working directory. On Windows, `LLGSS_WINDOWS_PORTABLE_INSTALL=ON` (default) installs a flat portable layout (`llgss.exe` + `web/` + `README.md`).

### Linux AppImage

```bash
# Stage AppDir and run readelf proprietary linkage audit (works without appimagetool)
./packaging/linux/build-appimage.sh --build-dir build/linux-release --skip-build --stage-only

# Build full AppImage + .sha256 (requires linuxdeploy or appimagetool on PATH)
./packaging/linux/build-appimage.sh --build-dir build/linux-release --skip-build
```

Release AppImages should be built on an **Ubuntu 22.04 LTS (`glibc 2.35`)** baseline when feasible so they run cleanly across Ubuntu LTS, Fedora, and Arch/CachyOS. Install `linuxdeploy` on `PATH` to bundle non-system shared libraries (FFmpeg/Opus); `appimagetool` packs the staged `AppDir` as-is.

### Linux Flatpak

The least-privilege manifest at [packaging/linux/io.github.llgss.LLGSS.yml](packaging/linux/io.github.llgss.LLGSS.yml) requests only `--share=network`, `--socket=wayland`, `--filesystem=xdg-run/pipewire-0`, `--talk-name=org.freedesktop.portal.Desktop`, and `--device=dri` (no root, no `--filesystem=host`).

```bash
flatpak-builder --user --install --force-clean build/flatpak packaging/linux/io.github.llgss.LLGSS.yml
flatpak run io.github.llgss.LLGSS --profile auto
```

Note: Building Flatpak bundles requires network access to download `org.freedesktop.Platform` / `org.freedesktop.Sdk` `24.08`, the `org.freedesktop.Platform.ffmpeg-full` extension, and CMake `FetchContent` sources (`libdatachannel`).

### Windows Portable ZIP

Run from **Developer PowerShell for VS 2022** after building `windows-msvc-release`:

```powershell
powershell -ExecutionPolicy Bypass -File .\packaging\windows\package-windows.ps1 `
  -BuildDir .\build\windows-msvc-release `
  -DllDir C:\vcpkg\installed\x64-windows\bin `
  -OutDir .\dist
```

This stages `llgss.exe`, `web/`, `README.md`, `LICENSE` (if present), and required runtime DLLs, refuses to bundle `nvcuda.dll`/`nvEncodeAPI64.dll`/`nvEncodeAPI.dll`/`nvcuvid.dll` (and checks PE imports with `dumpbin.exe` when available), and emits `dist\llgss-<version>-windows-x64.zip` plus a `.sha256` file.

Verify checksum on Windows:
```powershell
Get-FileHash .\dist\llgss-*-windows-x64.zip -Algorithm SHA256
Get-Content .\dist\llgss-*-windows-x64.zip.sha256
```

### Automated CI & Tag Releases

- **CI ([.github/workflows/ci.yml](.github/workflows/ci.yml)):** Runs on `push` to `master` and every pull request: `firewall-script-check`, `linux-debug` (`unit|integration`, Playwright `e2e`, `readelf -d` linkage audit), `linux-asan`, `linux-tsan`, `linux-release-stage` (install + `AppDir --stage-only` + `/tmp` smoke test), and `windows-msvc` (Debug `unit|integration` + Release portable ZIP artifact).
- **Releases ([.github/workflows/release.yml](.github/workflows/release.yml)):** Triggered on `v*` tags (or manual `workflow_dispatch` dry-run). Builds and uploads `llgss-<version>-x86_64.AppImage`, `llgss-<version>-windows-x64.zip`, and unified `SHA256SUMS.txt`.

Verify downloads on Linux:
```bash
sha256sum -c SHA256SUMS.txt --ignore-missing
```

## Troubleshooting & Notes

- **LG webOS shows `profile-level-id=64001f` in logs/HUD:** Expected under `level-asymmetry-allowed=1`. The TV advertises `64001f` (High L3.1) as its send cap while `h264_nvenc`/`libx264` continues encoding `64002a` (High L4.2) 1080p60 cleanly.
- **Windows dual-GPU laptop (e.g. AMD/Intel iGPU display + NVIDIA dGPU):** `FFmpegVideoEncoder` automatically rejects mismatched D3D11 adapters by PCI vendor ID before invoking `AV_HWDEVICE_TYPE_D3D11VA` and switches cleanly to CPU NV12 staging (`--force-shm` forces CPU staging from frame 1).
- **Windows non-RFC1918 LAN/hotspot IP rejected (or Linux `llgss-firewall` error):** By default `--lan-only` allows only loopback and RFC1918 ranges (`10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16`). If your network assigns another local subnet (`/16`–`/32`), pass `--allow-non-lan` (and `--bind <your-ip>` on Windows if binding a specific adapter). Rejected peers are logged explicitly to `stderr`.
- **Windows cursor tracking:** `DxgiVideoCapture` tracks `PointerPosition` + `GetFramePointerShape` (`COLOR`, `MASKED_COLOR`, `MONOCHROME`) and handles mouse-only updates over static desktops on both zero-copy D3D11 and CPU staging paths.
- **Black screen or `0 fps` on Wayland:** Run with `[llgss][pw-video]` terminal logs visible to inspect the negotiated format, modifier, and buffer state. Make sure you shared an active monitor/window in the portal prompt and are running the latest build (supports `0/1` variable/damage-driven Wayland framerates).
- **DMA-BUF vs SHM on NVIDIA:** Direct `AV_PIX_FMT_DRM_PRIME` zero-copy import targets `h264_vaapi` (AMD/Intel/Mesa). On proprietary NVIDIA (`h264_nvenc`) or software (`libx264`), LLGSS automatically falls back to `MemFd`/SHM → `NV12` without hard-linking `libcuda`.
- **High latency on Wi-Fi:** Try lowering bitrate (e.g. `--bitrate-kbps 10000`) and check the `jb XXms` jitter-buffer readout in the browser HUD (`m` key).
- **Soak test flags `capture_ms_p95` or `encode_ms_p95` with 0% drops:**
  - On live PipeWire capture, `capture_ms` currently includes `AcquireFrame()` vsync wait time (~16.7 ms p50 at 60 FPS) because `LastCaptureWorkUs()` is only wired in `SyntheticVideoCapture` so far.
  - Under `linux-pipewire-shm` fallback (or when running headless Chromium decoding 1080p60 on the same host in `--binary` mode), `h264_nvenc` pays CPU->VRAM upload/contention (~9–12 ms p95 vs ~5.3 ms standalone HIL). Pass `--max-capture-p95-ms` / `--max-encode-p95-ms` to tune alerts for those modes.
- **Headless Chromium loopback ICE timeout:** Loopback `recvonly` WebRTC requires `--disable-features=WebRtcHideLocalIpsWithMdns` (already enabled in `test_webrtc_e2e.py` and `benchmark_latency.py`).
- **Firewall rules left behind after a hard kill:** Run `sudo ./scripts/linux/llgss-firewall.sh down` (only removes rules tagged `LLGSS-MANAGED`).
- **Systemd service example:** See [scripts/linux/llgss.service.example](scripts/linux/llgss.service.example) for running LLGSS as a user service.

## Repository Layout

```text
LLGSS/
├── CMakeLists.txt
├── CMakePresets.json              # linux-{debug,asan,tsan,release}, windows-msvc-*
├── cmake/                         # Linkage audit script & narrow TSan suppressions
├── packaging/
│   ├── linux/                     # AppImage builder, AppRun, .desktop, SVG icon, Flatpak manifest
│   └── windows/                   # Portable ZIP PowerShell packager + SHA-256 emitter
├── .github/workflows/             # CI matrix (ci.yml) & tag release pipeline (release.yml)
├── src/
│   ├── core/                      # Clock, interfaces, SPSC buffer, histograms, telemetry, bitrate SM, PipelineCoordinator
│   ├── codec/                     # HardwareProber, FFmpegVideoEncoder (SetBitrate, DRM_PRIME, D3D11), OpusAudioEncoder, H.264 Annex-B
│   ├── net/                       # WebRtcTransport (RTCP RR observer), SignalingServer (/metrics, /health), TLS cert gen
│   ├── platform/
│   │   ├── linux/                 # UniqueFd, SPA parser/RGB32->NV12, token store, DMA-BUF fallback, Portal & PipeWire
│   │   └── windows/               # OS-agnostic display selector, recovery SM, WASAPI resampler + WIN32 DXGI/WASAPI adapters
│   └── main.cpp                   # Daemon CLI (--synthetic, live Linux/Windows capture flags)
├── web/                           # Vanilla HTML5/JS WebRTC client (index.html, app.js)
├── scripts/linux/                 # Unprivileged-daemon ufw wrappers & systemd user unit example
├── spikes/webos_webrtc_probe/     # Phase 0 standalone LG webOS WebRTC validation spike
├── tests/
│   ├── fakes/                     # SyntheticVideoCapture & SyntheticAudioCapture
│   ├── unit/                      # GoogleTest unit & sanitizer suites
│   ├── integration/               # Codec, WebRTC loopback, fault-injection, PipeWire audio, and HIL tests
│   └── e2e/                       # Playwright Chromium E2E test & benchmark_latency.py soak runner
└── documentations/                # HLD, phased execution plan, testing architecture (.tex + .pdf)
```

## Architecture & Target Latency Budget

| Layer | Linux (Implemented) | Windows (Implemented; MSVC/HIL Pending) |
| --- | --- | --- |
| **Video Capture** | XDG Desktop Portal + PipeWire (`DMA-BUF` / `SHM`) | DXGI Desktop Duplication (`ID3D11Texture2D` / CPU `NV12`) |
| **Audio Capture** | PipeWire monitor sink (48 kHz stereo PCM) | WASAPI Loopback (44.1/48/96 kHz → 48 kHz stereo PCM) |
| **Video Encode** | FFmpeg: `h264_nvenc` / `h264_vaapi` / `libx264` | FFmpeg: `h264_nvenc` / `h264_amf` / `h264_qsv` / `libx264` |
| **Audio Encode** | `libopus` (48 kHz stereo, 128 kbps, 10 ms) | `libopus` (48 kHz stereo, 128 kbps, 10 ms) |
| **Transport** | `libdatachannel` (WebRTC UDP/SRTP) + HTTP/WS/HTTPS/WSS | `libdatachannel` (WebRTC UDP/SRTP) + HTTP/WS/HTTPS/WSS |
| **Client** | Vanilla HTML5/JS (LG webOS / desktop browsers) | Vanilla HTML5/JS (LG webOS / desktop browsers) |

| Pipeline Stage | Target Budget | Measured (Linux, `h264_nvenc`) | Notes |
| --- | --- | --- | --- |
| Frame Capture + Vsync Wait | 1.0 – 2.0 ms | Unisolated (~16.7 ms wall) | PipeWire `AcquireFrame` wall time currently includes vsync wait |
| Color Conversion (RGB → NV12) | 0.5 – 1.5 ms | CPU path (SHM) | NVIDIA/SHM fallback converts on CPU (no CUDA kernel path) |
| Hardware Video Encode (1080p60) | 3.0 – 6.0 ms | 3.08 / 3.47 / 3.57 ms (p50/p95/p99) | Standalone HIL; ~9–12 ms under SHM + co-located browser decode |
| RTP Packetization & LAN Transit | 1.0 – 3.0 ms | Sub-ms pkt; RTT varies | Wired Ethernet preferred; Wi-Fi contention adds jitter |
| LG webOS Jitter Buffer + HW Decode | 10.0 – 16.0 ms | TV-dependent | Client requests `playoutDelayHint=0` / `jitterBufferTarget=0` |
| TV Display Scanout (Game Mode) | 8.0 – 12.0 ms | Not isolated | Panel/Game Mode dependent |
| **Total Glass-to-Glass Latency** | **23.5 – 40.5 ms** | **~100 – 150 ms observed** | Gap reflects CPU SHM path, pacing, TV buffering, Wi-Fi, scanout |

## License

MIT License — see [LICENSE](LICENSE).

## Documentation

- High-Level Design: [documentations/HLD.pdf](documentations/HLD.pdf) ([source](documentations/HLD.tex))
- Phased Execution Plan: [documentations/llgss_phased_execution_plan.pdf](documentations/llgss_phased_execution_plan.pdf) ([source](documentations/llgss_phased_execution_plan.tex))
- Testing & Verification Architecture: [documentations/llgss_testing_verification_architecture.pdf](documentations/llgss_testing_verification_architecture.pdf) ([source](documentations/llgss_testing_verification_architecture.tex))

To rebuild PDFs after editing any `.tex` file (uses `tectonic`, or falls back to `xelatex`/`lualatex`/`pdflatex`):

```bash
python3 documentations/code/tex_to_pdf.py
```
