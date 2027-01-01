# LLGSS — Low-Latency Game Streaming Service

LLGSS is a self-hosted **C++20** daemon that captures desktop video (**1080p @ 60 FPS**) and system audio (**48 kHz stereo**) on Linux or Windows and streams over LAN to an **LG webOS TV browser** (or any modern desktop browser) via **WebRTC**. **View only for now** — remote controller, keyboard, and mouse input injection are deferred to v2.

Observed glass-to-glass latency today is **~100–150 ms** (with a design goal of **under 40 ms**). Native binaries only — no Docker, no GStreamer, no monolithic `libwebrtc`, and no hard-linked proprietary GPU libraries (`libcuda` / `libnvidia-encode` / `libnvcuvid`).

## Downloads (`v0.1.0`)

Download the latest prebuilt binaries and checksums from [GitHub Releases](https://github.com/Sathyanarayanaa-T/LLGSS/releases/latest):

| Platform | Artifact | Notes |
| --- | --- | --- |
| Linux (x86_64) | [`llgss-0.1.0-x86_64.AppImage`](https://github.com/Sathyanarayanaa-T/LLGSS/releases/download/v0.1.0/llgss-0.1.0-x86_64.AppImage) | Requires `GLIBC_2.38+` (Ubuntu 24.04+ / Arch / Fedora; Ubuntu 22.04 not supported) |
| Windows (x64) | [`llgss-0.1.0-windows-x64.zip`](https://github.com/Sathyanarayanaa-T/LLGSS/releases/download/v0.1.0/llgss-0.1.0-windows-x64.zip) | Requires VC++ 2015–2022 Redistributable (x64) |
| Checksums | [`SHA256SUMS.txt`](https://github.com/Sathyanarayanaa-T/LLGSS/releases/download/v0.1.0/SHA256SUMS.txt) | SHA-256 verification for both archives |

## Quick Start

Launching `llgss` (or `llgss.exe`) with no arguments opens the loopback **Host Control UI** at `http://127.0.0.1:18080/` in your default browser.

=== "Linux (AppImage)"

    !!! warning "System Requirement"
        The prebuilt AppImage requires **`GLIBC_2.38+`** (built on Ubuntu 24.04). **Ubuntu 22.04 (`GLIBC_2.35`) is not supported** — build from source or use Flatpak on older distributions.

    1. Download and verify `llgss-0.1.0-x86_64.AppImage`:

        ```bash
        mkdir -p ~/Applications && cd ~/Applications
        curl -fSLO https://github.com/Sathyanarayanaa-T/LLGSS/releases/download/v0.1.0/llgss-0.1.0-x86_64.AppImage
        curl -fSLO https://github.com/Sathyanarayanaa-T/LLGSS/releases/download/v0.1.0/SHA256SUMS.txt
        sha256sum -c --ignore-missing SHA256SUMS.txt
        chmod +x llgss-0.1.0-x86_64.AppImage
        ```

    2. Launch the Host Control UI (add `--appimage-extract-and-run` if `fuse2` is not installed):

        ```bash
        ./llgss-0.1.0-x86_64.AppImage
        ```

    3. Click **Start Streaming**, approve the Wayland ScreenCast prompt, and open the displayed `https://<your-lan-ip>:8443/?token=...` URL on your TV or browser.

=== "Windows (Portable ZIP)"

    1. Install the [Microsoft Visual C++ 2015–2022 Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe) if not already installed, then extract `llgss-0.1.0-windows-x64.zip` (for example, to `C:\Apps\LLGSS`).
    2. Double-click `llgss.exe` to open the Host Control UI at `http://127.0.0.1:18080/`.
    3. Use the **Firewall & LAN Access** card if prompted (Private network profile required), click **Start Streaming**, and open the displayed `https://<your-lan-ip>:8443/?token=...` URL on your TV or browser.

For full install options (Flatpak, desktop shortcuts, and building from source), see [Install](install.md).

## Latency Budget Snapshot

| Pipeline Stage | Target Budget | Measured (Linux, `h264_nvenc`) |
| --- | --- | --- |
| Frame Capture + Vsync Wait | 1.0 – 2.0 ms | Unisolated (~16.7 ms wall) |
| Color Conversion (RGB → NV12) | 0.5 – 1.5 ms | CPU path (SHM) |
| Hardware Video Encode (1080p60) | 3.0 – 6.0 ms | 3.08 / 3.47 / 3.57 ms (p50/p95/p99) |
| RTP Packetization & LAN Transit | 1.0 – 3.0 ms | Sub-ms pkt; RTT varies |
| LG webOS Jitter Buffer + HW Decode | 10.0 – 16.0 ms | TV-dependent |
| TV Display Scanout (Game Mode) | 8.0 – 12.0 ms | Not isolated |
| **Total Glass-to-Glass Latency** | **23.5 – 40.5 ms** | **~100 – 150 ms observed** |

See [Security & Architecture](architecture.md#target-vs-measured-latency) for notes on the gap between standalone encode measurements and observed glass-to-glass latency.

## Documentation Map

- **[How It Works](how-it-works.md):** Single-frame pipeline diagram showing copies, drop queues, and latency stages.
- **[Install](install.md):** Prebuilt releases, checksum verification, Flatpak, and building from source on Linux and Windows.
- **[Usage & CLI](usage.md):** Host Control UI, TV/browser connection, viewer shortcuts, headless CLI, `/metrics`, and full flag reference.
- **[Troubleshooting](troubleshooting.md):** `libfuse.so.2`, VC++ runtime DLLs, webOS H.264 profile negotiation, dual-GPU laptops, firewalls, and Wi-Fi latency.
- **[Security & Architecture](architecture.md):** Security model, pipeline layers, latency breakdown, repository layout, and `v0.1.0` status.
- **[Testing & Packaging](testing.md):** 5-tier CTest pyramid, Playwright E2E, soak benchmark, local packaging, and CI/release workflows.
- **[Contributing](https://github.com/Sathyanarayanaa-T/LLGSS/blob/master/CONTRIBUTING.md):** Branching, architectural boundaries, linkage rules, and required gates.
