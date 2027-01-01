# Changelog

All notable changes to GHostDMI are documented in this file.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [1.0.1] - 2027-01-01

*First release published under the **GHostDMI** name (`ghostdmi-1.0.1-x86_64.AppImage`, `ghostdmi-1.0.1-windows-x64.zip`, `SHA256SUMS.txt`).*

### Changed
- Renamed project, C++ namespaces, CMake targets, binary (`ghostdmi`), scripts, packaging metadata, docs, and design doc PDFs from **LLGSS** to **GHostDMI** (tagline: **Possess your TV.**). Repository and GitHub Pages URLs updated to `Sathyanarayanaa-T/GHostDMI` and `https://sathyanarayanaa-t.github.io/GHostDMI/`.
- Redesigned the loopback Host Control UI (`web/control.html`, `web/control.css`, `web/control.js`) into a 2-column responsive desktop-utility layout with 4 views (`Overview`, `Display & Quality`, `Network & Access`, `Advanced`), Light & Neutral Graphite Dark themes, floating dirty-state save bar, custom accessible toggles/segmented controls/range slider, conditional inputs (`Custom` resolution/FPS, audio device, pairing token), collapsed `Encoding Details` drawer, promoted `Viewer Security & Pairing`, and Help dialog.
- Replaced placeholder SVG logos with the GHostDMI PNG/ICO assets across `web/`, `docs/`, `README.md`, Linux AppImage/Flatpak packaging, and Windows EXE/shortcut packaging (`packaging/windows/ghostdmi.rc`, `Install-Shortcut.ps1`, `package-windows.ps1`).
- Migrated all GitHub Actions across `ci.yml`, `release.yml`, and `docs.yml` to latest stable Node 24 (or composite) releases pinned by full 40-char commit SHA; replaced third-party `ilammy/msvc-dev-cmd` with a built-in PowerShell `vswhere.exe` + `vcvars64.bat` step.
- Hardened `release.yml` to run the full CI suite via `workflow_call` before building/publishing, reject invalid tags/missing versions on non-dry-run dispatches, and pin `linuxdeploy` (`1-alpha-20251107-1`) with SHA-256 verification.
- Updated `docs.yml` to pin `mkdocs-material==9.8.3` and run `mkdocs build --strict` on pull requests.

### Added
- MkDocs Material GitHub Pages site (`mkdocs.yml`, `docs/`) with a monochrome dark-first theme, grouped left sidebar, hero + bento home page, and `docs/how-it-works.md` single-frame pipeline diagram (`docs/assets/frame-pipeline.svg`).
- Community and compliance files: `CONTRIBUTING.md`, `SECURITY.md`, `CODE_OF_CONDUCT.md`, `CHANGELOG.md`, `THIRD_PARTY_NOTICES.md`, `licenses/` (official SPDX + `libopus` texts), GitHub issue forms, PR template, and Dependabot config.
- Automated GPL-3.0-or-later binary compliance in `packaging/windows/package-windows.ps1` and `packaging/linux/build-appimage.sh`: bundles `LICENSE`, `THIRD_PARTY_NOTICES.md`, `licenses/`, and a generated `SOURCE_OFFER.txt` (commit SHA, library/DLL SHA-256 inventory, `vcpkg`/`dpkg` versions, and GPLv3 Section 6(b) 3-year written source offer); excludes accidental `pkgconf*.dll` from Windows ZIPs; verifies compliance files in `ci.yml` and `release.yml`.

## [0.1.0] - 2026-12-31

*Published under the original name **LLGSS** (`llgss-0.1.0-x86_64.AppImage`, `llgss-0.1.0-windows-x64.zip`, `SHA256SUMS.txt`).*

### Added
- **Core pipeline & fakes (PR #1, #2):** C++20 core interfaces, SPSC drop-oldest ring buffers, synthetic 1080p60 NV12 / 440 Hz test captures, `NetworkConfig`, Linux `ufw` firewall helper scripts, and Phase 0 LG webOS WebRTC probe.
- **Encoding engine (PR #3):** Runtime `HardwareProber` (`h264_nvenc` / `h264_vaapi` / `h264_amf` / `h264_qsv` / `libx264`), `FFmpegVideoEncoder`, `OpusAudioEncoder` (48 kHz stereo, 128 kbps), H.264 Annex-B SPS profile validation, and proprietary GPU linkage audit (`cmake/CheckNoProprietaryLinkage.cmake`).
- **WebRTC transport & viewer (PR #4):** `libdatachannel` UDP/SRTP transport (`50000–50031`), embedded HTTP/WS (`:8080`) and self-signed HTTPS/WSS (`:8443`) signaling, vanilla HTML5/JS viewer with stats HUD (`m` key), audio unlock, and manual keyframe button.
- **Linux capture adapter (PR #5):** XDG Desktop Portal session with atomic `restore_token` storage (`0600`), PipeWire video (`DMA-BUF` with `MemFd`/SHM fallback), and PipeWire desktop audio capture.
- **Telemetry & recovery (PR #6):** `GET /metrics` JSON endpoint, `LatencyHistogram` (p50/p95/p99), `BitrateController`, fault-injection tests, and `tests/e2e/benchmark_latency.py` soak harness.
- **Windows capture adapter (PR #7):** DXGI Desktop Duplication (`ID3D11Texture2D` with CPU NV12 fallback and dual-GPU vendor guard), hardware cursor compositing, WASAPI loopback audio resampling, and multi-subnet/port-fallback ergonomics.
- **Packaging, CI/release & Host Control UI (PR #8):** Linux AppImage & Flatpak manifest, Windows portable ZIP + `Install-Shortcut.ps1`, GitHub Actions CI & release pipelines, MIT `LICENSE`, loopback Host Control UI (`--ui`), pairing-token auth, CSWSH `Origin == Host` check, active-session takeover guard, and `pkexec` Linux firewall card.

### Fixed
- **Windows stability & UX (PR #9):** Host H.264 profile override handling, `Stop()` race fix, `EAGAIN` fallback log spam, virtual/VPN adapter filtering (displaying up to 2 LAN/Wi-Fi IPs Ethernet-first), zero-arg `--ui` launch, and native Windows UAC firewall prompt.
- **Test stability (PR #10):** Waited for keyframe emission in `EncodedPacketDropRequestsKeyframe`.

[Unreleased]: https://github.com/Sathyanarayanaa-T/GHostDMI/compare/v1.0.1...HEAD
[1.0.1]: https://github.com/Sathyanarayanaa-T/GHostDMI/compare/v0.1.0...v1.0.1
[0.1.0]: https://github.com/Sathyanarayanaa-T/GHostDMI/releases/tag/v0.1.0
