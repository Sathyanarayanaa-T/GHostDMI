# Security & Architecture

## Security Model

- **Unprivileged daemon:** Never invokes `sudo`. Firewall changes use `pkexec` (Linux `ufw`) or UAC (Windows `netsh`) only when requested.
- **LAN-only by default:** `--lan-only` restricts signaling peers, ICE candidates, and firewall rules to RFC1918 private subnets + loopback. Non-RFC1918 local subnets (`/16`–`/32`) require explicit opt-in (`--allow-non-lan`), and wildcards (`0.0.0.0/0`, `/8`) are rejected by `ghostdmi-firewall.sh`.
- **Viewer authentication:** Generates a random per-run pairing token required on `/ws` and non-loopback `/metrics` (override with `--auth-token` or opt out with `--no-auth`).
- **Browser defenses:** WebSocket `Origin == Host` validation blocks cross-site WebSocket hijacking (CSWSH); active-session takeover returns `409` unless `--allow-takeover` is enabled.
- **Loopback Control UI:** Binds strictly to `127.0.0.1` with a strict CSP (`style-src 'self'`) and per-session CSRF token (`X-GHostDMI-Token`).
- **Zero proprietary linkage:** [`cmake/CheckNoProprietaryLinkage.cmake`](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/cmake/CheckNoProprietaryLinkage.cmake) runs `readelf -d` in tests, CI, and packaging to guarantee `libcuda`, `libnvidia-encode`, and `libnvcuvid` are never hard-linked. Windows packaging similarly refuses `nvcuda.dll`, `nvEncodeAPI*.dll`, and `nvcuvid.dll`.

## Pipeline Layers

| Layer | Linux | Windows |
| --- | --- | --- |
| **Video Capture** | XDG Desktop Portal + PipeWire (`DMA-BUF` / `SHM`) | DXGI Desktop Duplication (`ID3D11Texture2D` / CPU `NV12`) |
| **Audio Capture** | PipeWire monitor sink (48 kHz stereo PCM) | WASAPI Loopback (44.1/48/96 kHz → 48 kHz stereo PCM) |
| **Video Encode** | FFmpeg: `h264_nvenc` / `h264_vaapi` / `libx264` | FFmpeg: `h264_nvenc` / `h264_amf` / `h264_qsv` / `libx264` |
| **Audio Encode** | `libopus` (48 kHz stereo, 128 kbps, 10 ms) | `libopus` (48 kHz stereo, 128 kbps, 10 ms) |
| **Transport** | `libdatachannel` (WebRTC UDP/SRTP) + HTTP/WS/HTTPS/WSS | `libdatachannel` (WebRTC UDP/SRTP) + HTTP/WS/HTTPS/WSS |
| **Client / UI** | Vanilla HTML5/JS viewer + loopback Host Control UI | Vanilla HTML5/JS viewer + loopback Host Control UI |

## Target vs Measured Latency

| Pipeline Stage | Target Budget | Measured (Linux, `h264_nvenc`) | Notes |
| --- | --- | --- | --- |
| Frame Capture + Vsync Wait | 1.0 – 2.0 ms | Unisolated (~16.7 ms wall) | PipeWire `AcquireFrame` wall time currently includes vsync wait |
| Color Conversion (RGB → NV12) | 0.5 – 1.5 ms | CPU path (SHM) | NVIDIA/SHM fallback converts on CPU (no CUDA kernel path) |
| Hardware Video Encode (1080p60) | 3.0 – 6.0 ms | 3.08 / 3.47 / 3.57 ms (p50/p95/p99) | Standalone HIL; ~9–12 ms under SHM + co-located browser decode |
| RTP Packetization & LAN Transit | 1.0 – 3.0 ms | Sub-ms pkt; RTT varies | Wired Ethernet preferred; Wi-Fi contention adds jitter |
| LG webOS Jitter Buffer + HW Decode | 10.0 – 16.0 ms | TV-dependent | Client requests `playoutDelayHint=0` / `jitterBufferTarget=0` |
| TV Display Scanout (Game Mode) | 8.0 – 12.0 ms | Not isolated | Panel/Game Mode dependent |
| **Total Glass-to-Glass Latency** | **23.5 – 40.5 ms** | **~100 – 150 ms observed** | Gap reflects CPU SHM path, pacing, TV buffering, Wi-Fi, scanout |

## Repository Layout

```text
GHostDMI/
├── CMakeLists.txt
├── CMakePresets.json              # linux-{debug,asan,tsan,release}, windows-msvc-*
├── cmake/                         # Linkage audit script & narrow TSan suppressions
├── packaging/
│   ├── linux/                     # AppImage builder, AppRun, .desktop, SVG icon, Flatpak manifest
│   └── windows/                   # Portable ZIP packager + Install-Shortcut.ps1
├── .github/workflows/             # CI matrix (ci.yml), release pipeline (release.yml), docs (docs.yml)
├── docs/                          # MkDocs Material user documentation site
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

## Current Release Status (`v0.1.0`)

- **Linux:** End-to-end streaming, Host Control UI, `ufw` `pkexec` integration, and cross-distro CI AppImage Playwright E2E verified.
- **Windows:** CI MSVC Debug tests + Release portable ZIP build pass. Runtime tested on Windows 10/11 (with PR #9 fixing host H.264 profile override, `Stop()` race, `EAGAIN` fallback spam, virtual/VPN adapter filtering, zero-arg `--ui`, and UAC firewall prompts).
- **Still pending broader validation:** clean Ubuntu/Fedora desktop AppImage GUI smoke, online Flatpak build, and live Windows `v0.1.0` HIL / LG webOS TV re-verification.
- **Deferred to v2 (hooks kept):** virtual extended display (`DisplayTarget`) and remote input injection (`ghostdmi-input` WebRTC DataChannel).

## Design Documents

The original engineering design documents live in `documentations/` as LaTeX sources and compiled PDFs:

- High-Level Design: [HLD.pdf](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/documentations/HLD.pdf) ([source](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/documentations/HLD.tex))
- Phased Execution Plan: [ghostdmi_phased_execution_plan.pdf](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/documentations/ghostdmi_phased_execution_plan.pdf) ([source](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/documentations/ghostdmi_phased_execution_plan.tex))
- Testing & Verification Architecture: [ghostdmi_testing_verification_architecture.pdf](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/documentations/ghostdmi_testing_verification_architecture.pdf) ([source](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/documentations/ghostdmi_testing_verification_architecture.tex))
