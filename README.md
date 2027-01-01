<p align="center">
  <img src="assets/ghostdmi-logo.png" alt="GHostDMI logo" width="128" height="128">
</p>

# GHostDMI — Possess your TV.

[![CI](https://github.com/Sathyanarayanaa-T/GHostDMI/actions/workflows/ci.yml/badge.svg)](https://github.com/Sathyanarayanaa-T/GHostDMI/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/Sathyanarayanaa-T/GHostDMI)](https://github.com/Sathyanarayanaa-T/GHostDMI/releases/latest)
[![Docs](https://github.com/Sathyanarayanaa-T/GHostDMI/actions/workflows/docs.yml/badge.svg)](https://sathyanarayanaa-t.github.io/GHostDMI/)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20Windows-lightgrey.svg)](#quick-start)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)](CMakeLists.txt)

A lean, self-hosted **C++20** daemon that captures desktop video (**1080p @ 60 FPS**) and system audio (**48 kHz stereo**) on Linux or Windows and streams over LAN to an **LG webOS TV browser** (or any modern desktop browser) via **WebRTC**. **View only for now** — remote controller, keyboard, and mouse input injection are deferred to v2. Observed glass-to-glass latency today is **~100–150 ms** (design goal: **under 40 ms**). Native binaries only — no Docker, no GStreamer, no monolithic `libwebrtc`, and no hard-linked proprietary GPU libraries (`libcuda` / `libnvidia-encode` / `libnvcuvid`).

> **Note:** Renamed from **LLGSS** to **GHostDMI**. Prebuilt `v0.1.0` archives on GitHub Releases still use `llgss-0.1.0-*` filenames; future releases will publish `ghostdmi-<version>-*`.

## Documentation

Full guides and reference material are published on **[GitHub Pages](https://sathyanarayanaa-t.github.io/GHostDMI/)**:

- **[How It Works](docs/how-it-works.md)** — Single-frame pipeline diagram showing copies, drop queues, and latency stages
- **[Install](docs/install.md)** — Prebuilt releases, checksums, Flatpak, and building from source (Linux & Windows)
- **[Usage & CLI](docs/usage.md)** — Host Control UI, TV/browser setup, viewer controls, headless mode, `/metrics`, and flags
- **[Troubleshooting](docs/troubleshooting.md)** — `libfuse.so.2`, VC++ runtime DLLs, webOS H.264 profiles, dual-GPU laptops, firewalls, Wi-Fi
- **[Security & Architecture](docs/architecture.md)** — Security model, pipeline layers, latency breakdown, repo layout, `v0.1.0` status
- **[Testing & Packaging](docs/testing.md)** — 5-tier CTest pyramid, Playwright E2E, soak runner, local packaging, CI/release workflows

## Quick Start

Download the latest release from **[GitHub Releases](https://github.com/Sathyanarayanaa-T/GHostDMI/releases/latest)**. Launching `ghostdmi` (or `llgss` on `v0.1.0`) with no arguments opens the loopback **Host Control UI** at `http://127.0.0.1:18080/`.

### Linux (AppImage)

Requires **`GLIBC_2.38+`** (built on Ubuntu 24.04; **Ubuntu 22.04 is not supported** — use Flatpak or build from source on older distros).

```bash
mkdir -p ~/Applications && cd ~/Applications
curl -fSLO https://github.com/Sathyanarayanaa-T/GHostDMI/releases/download/v0.1.0/llgss-0.1.0-x86_64.AppImage
curl -fSLO https://github.com/Sathyanarayanaa-T/GHostDMI/releases/download/v0.1.0/SHA256SUMS.txt
sha256sum -c --ignore-missing SHA256SUMS.txt
chmod +x llgss-0.1.0-x86_64.AppImage
./llgss-0.1.0-x86_64.AppImage
```

Add `--appimage-extract-and-run` if `fuse2` (`libfuse.so.2`) is not installed (e.g. Arch / CachyOS). See [docs/install.md](docs/install.md) for `.desktop` launchers, `ufw` `pkexec` setup, Flatpak, and source builds.

### Windows (Portable ZIP)

1. Install the [Microsoft Visual C++ 2015–2022 Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe) if not already installed.
2. Download `llgss-0.1.0-windows-x64.zip` and `SHA256SUMS.txt`, verify with `Get-FileHash`, and extract (e.g. to `C:\Apps\GHostDMI`).
3. Double-click `llgss.exe` (`ghostdmi.exe` on newer source builds), allow LAN access via the **Firewall & LAN Access** card (UAC, Private profile), and click **Start Streaming**.

Open the displayed `https://<your-lan-ip>:8443/?token=...` URL on your LG webOS TV (enable **Game Mode**) or browser. See [docs/install.md](docs/install.md) for `Install-Shortcut.ps1` and `vcpkg` source builds.

## Pipeline & Latency Summary

| Layer | Linux | Windows |
| --- | --- | --- |
| **Video Capture** | XDG Desktop Portal + PipeWire (`DMA-BUF` / `SHM`) | DXGI Desktop Duplication (`ID3D11Texture2D` / CPU `NV12`) |
| **Audio Capture** | PipeWire monitor sink (48 kHz stereo PCM) | WASAPI Loopback (resampled to 48 kHz stereo PCM) |
| **Video Encode** | `h264_nvenc` / `h264_vaapi` / `libx264` | `h264_nvenc` / `h264_amf` / `h264_qsv` / `libx264` |
| **Audio Encode** | `libopus` (48 kHz stereo, 128 kbps, 10 ms) | `libopus` (48 kHz stereo, 128 kbps, 10 ms) |
| **Transport** | `libdatachannel` (WebRTC UDP/SRTP) + HTTP/WS/HTTPS/WSS | `libdatachannel` (WebRTC UDP/SRTP) + HTTP/WS/HTTPS/WSS |

| Pipeline Stage | Target Budget | Measured (Linux, `h264_nvenc`) |
| --- | --- | --- |
| Frame Capture + Vsync Wait | 1.0 – 2.0 ms | Unisolated (~16.7 ms wall) |
| Color Conversion (RGB → NV12) | 0.5 – 1.5 ms | CPU path (SHM) |
| Hardware Video Encode (1080p60) | 3.0 – 6.0 ms | 3.08 / 3.47 / 3.57 ms (p50/p95/p99) |
| RTP Packetization & LAN Transit | 1.0 – 3.0 ms | Sub-ms pkt; RTT varies |
| LG webOS Jitter Buffer + HW Decode | 10.0 – 16.0 ms | TV-dependent |
| TV Display Scanout (Game Mode) | 8.0 – 12.0 ms | Not isolated |
| **Total Glass-to-Glass Latency** | **23.5 – 40.5 ms** | **~100 – 150 ms observed** |

See [docs/architecture.md](docs/architecture.md) for the security model, repository layout, and latency notes.

## Status (`v0.1.0`)

- **Linux:** End-to-end streaming, Host Control UI, `ufw` `pkexec` integration, and cross-distro CI AppImage Playwright E2E verified.
- **Windows:** CI MSVC Debug tests and Release portable ZIP pass; runtime tested on Windows 10/11 (with PR #9 fixes).
- **Pending broader validation:** clean Ubuntu/Fedora desktop AppImage GUI smoke, online Flatpak build, and live Windows `v0.1.0` HIL / LG webOS TV re-verification.
- **Deferred to v2 (hooks kept):** virtual extended display (`DisplayTarget`) and remote input injection (`ghostdmi-input` WebRTC DataChannel).

## Contributing & License

See [CONTRIBUTING.md](CONTRIBUTING.md), [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md), [SECURITY.md](SECURITY.md), and [CHANGELOG.md](CHANGELOG.md). GHostDMI source code is **MIT** ([LICENSE](LICENSE)); prebuilt binaries bundle GPL-licensed FFmpeg/`x264` with OpenSSL 3.x and are distributed under **GPL-3.0-or-later** with `licenses/` and `SOURCE_OFFER.txt` inside each archive (see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).

Design documents: [HLD.pdf](documentations/HLD.pdf) ([source](documentations/HLD.tex)) · [Phased Execution Plan](documentations/ghostdmi_phased_execution_plan.pdf) ([source](documentations/ghostdmi_phased_execution_plan.tex)) · [Testing & Verification Architecture](documentations/ghostdmi_testing_verification_architecture.pdf) ([source](documentations/ghostdmi_testing_verification_architecture.tex))
