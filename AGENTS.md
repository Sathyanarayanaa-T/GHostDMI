# AGENTS.md — GHostDMI Context & Handoff

> Concise orientation file for AI coding sessions. Read **only** the referenced files you need for your current task—do not preload everything.

## Project Summary
**GHostDMI (Possess your TV.)**: Self-hosted **C++20** daemon capturing 1080p60 video + 48 kHz stereo audio on Linux/Windows and streaming over LAN to an **LG webOS TV browser** via **WebRTC** (<40 ms glass-to-glass latency target, Game Mode).

- **Remote:** `git@github.com:Sathyanarayanaa-T/GHostDMI.git` (`origin`, branch `master`)
- **Workspace:** repository root (run commands from the cloned `GHostDMI/` directory)
- **Stage:** Phase 7 implemented on branch `phase-7-packaging-ci-release` (all local Linux gates passed; ready for review before pushing/running CI & clean-distro/Windows release smoke).

## File Map (Read On Demand)
| Path | Purpose | When to read |
| --- | --- | --- |
| `AGENTS.md` | Session state, locked decisions, quality gates | Start of every session |
| `README.md`, `CONTRIBUTING.md`, `SECURITY.md`, `CHANGELOG.md`, `CODE_OF_CONDUCT.md`, `THIRD_PARTY_NOTICES.md` | Public repo overview, contributor rules, security, notices | Editing public repo entry points |
| `mkdocs.yml`, `docs/` | MkDocs Material user site (`index`, `how-it-works`, `install`, `usage`, `troubleshooting`, `architecture`, `testing`, `assets/`) | Editing GitHub Pages user guides |
| `documentations/HLD.tex` | Source of truth: full v1 HLD (371 lines, 8 sections + refs) | Implementing components, interfaces, or changing architecture |
| `documentations/ghostdmi_phased_execution_plan.tex` | Phased build roadmap (Phases 0–7) & exit gates (`.pdf` compiled) | Before starting or finishing any phase |
| `documentations/ghostdmi_testing_verification_architecture.tex` | 5-tier test pyramid, fakes, sanitizers, SLA assertions (`.pdf` compiled) | Writing tests, fakes, or CI workflows |
| `documentations/code/tex_to_pdf.py` | Python wrapper compiling `.tex` → `.pdf` (`tectonic`) | Updating doc build pipeline |
| `CMakeLists.txt` | Root C++20 build (`FetchContent` `libdatachannel` v0.25.0 + GTest v1.18.0, `pkg-config`, `COMPONENT ghostdmi` install rules) | Adding targets, deps, or install rules |
| `CMakePresets.json` | Build, ASan/UBSan, TSan, Release, Windows MSVC presets & CTest config | Building or running verification gates |
| `cmake/CheckNoProprietaryLinkage.cmake` | `readelf -d` audit blocking `libcuda`/`libnvidia-encode`/`libnvcuvid` | Auditing binary linkage |
| `cmake/tsan_suppressions.txt` | Narrow TSan suppression for upstream `libdatachannel` v0.25.0 race | Running `linux-tsan` |
| `spikes/webos_webrtc_probe/` | Phase 0 standalone LG webOS HTTP/WS + self-signed HTTPS/WSS WebRTC probe | Re-testing TV browser compatibility |
| `src/core/` | Shared C++20 clock, video/audio interfaces, `NetworkConfig`, `SpscRingBuffer`, `LatencyHistogram`, `TelemetryRegistry`, `BitrateController`, `PipelineCoordinator` | Implementing codecs, telemetry, recovery, or platform adapters |
| `src/codec/` | `h264_annexb`, `encoder_config`, `HardwareProber`, `FFmpegVideoEncoder` (`SetBitrate`, `DRM_PRIME`, `D3D11`), `OpusAudioEncoder`, `ffmpeg_raii.hpp` | Tuning encoding, probing, bitrate updates, or HW frames |
| `src/net/` | `rtp_timestamp`, `sdp_profile`, `signaling_protocol`, `signaling_socket`, `signaling_http` (Origin/token auth), `control_protocol`, `control_server`, `http_static`, `tls_cert`, `WebRtcTransport`, `SignalingServer` | Modifying WebRTC transport, TLS, signaling, auth, `/metrics`, or Control UI API |
| `src/platform/linux/` | Linux-only `UniqueFd`, `spa_format_parser`, `portal_token_store`, `dmabuf_fallback`, `firewall_manager` (`pkexec`), `XdgPortalSession`, `PipeWireVideoCapture`, `PipeWireAudioCapture` | Modifying Wayland/Portal capture, DMA-BUF fallback, firewall UI, or desktop audio |
| `src/platform/windows/` | OS-agnostic `dxgi_cursor_compositor`, `dxgi_display_selector`, `dxgi_recovery_state`, `wasapi_resampler` + `WIN32`-only `DxgiVideoCapture` & `WasapiAudioCapture` | Modifying Windows DXGI/WASAPI capture, cursor, recovery, or resampling |
| `web/` | Viewer (`index.html`, `app.js`) + loopback Host Control UI (`control.html`, `control.css`, `control.js`, `ghostdmi-logo.png`) | Updating browser/TV viewer or Host Control UI |
| `scripts/linux/` | Unprivileged-daemon `ufw` lifecycle helpers (`ghostdmi-firewall.sh`, `run-with-firewall.sh`, `ghostdmi.service.example`) | Running LAN-only TV tests or deploying on Linux |
| `packaging/`, `licenses/` | Linux AppImage/Flatpak, Windows ZIP packager (`SOURCE_OFFER.txt`, GPL-3.0-or-later texts), official SPDX license texts | Packaging releases or auditing bundles |
| `.github/workflows/` | `ci.yml` (Linux/Windows matrix), `release.yml` (tag/dry-run release), `docs.yml` (GitHub Pages MkDocs) | Updating CI, release, or docs automation |
| `tests/fakes/` | Headless `SyntheticVideoCapture` (1080p60 NV12 barcode) & `SyntheticAudioCapture` (48 kHz 440 Hz) | Writing unit, integration, or E2E tests |
| `tests/e2e/` | Playwright E2E (`test_webrtc_e2e.py`, skips exit 77 if missing) & `/metrics` latency/soak runner (`benchmark_latency.py`) | Running browser E2E, latency benchmarks, or 30-min soak |

### `HLD.tex` Section Guide (for targeted reads)
- `L54–65`: Engineering tenets · `L66–82`: v1 scope & future hooks
- `L83–122`: Architecture diagram & 4-thread SPSC ring-buffer model
- `L123–226`: Architectural decision trade-offs (Decisions 1–6)
- `L227–296`: C++20 interfaces (`DisplayTarget`, `GpuFrame`, `IVideoCapture`, `EncodedPacket`, `IVideoEncoder`), runtime HW probing, encoder tuning
- `L297–319`: Latency budget (23.5–40.5 ms) · `L320–344`: Failure modes, `/metrics`, v2 roadmap

## Locked-In Architectural Decisions
1. **Stack:** C++20 + FFmpeg (`libavcodec`) + `libdatachannel` (no GStreamer, Rust, or monolithic `libwebrtc`).
2. **Packaging:** Native binary (AppImage/Flatpak on Linux, standalone EXE on Windows); no Docker.
3. **Linux Capture:** XDG Desktop Portal + PipeWire (`DMA-BUF` zero-copy with `SHM` fallback); PipeWire audio.
4. **Windows Capture:** DXGI Desktop Duplication (`ID3D11Texture2D` zero-copy); WASAPI loopback audio.
5. **Codec / Tuning:** H.264 (AVC) NV12 4:2:0 — **Constrained Baseline (`42e02a`/`42e028`), Main (`4d002a`), and High (`64002a`) all work on LG webOS** when the encoded SPS matches the SDP `profile-level-id` (*mandatory:* enforce `cabac=1` for Main / `cabac=1:8x8dct=1` for High under `libx264` `ultrafast`, and advertise fallback profiles). 0 B-frames, `rc-lookahead=0`, single-frame VBV, CBR 15–20 Mbps, infinite GOP (IDR on PLI). Opus 48 kHz stereo, 128 kbps, 10–20 ms.
6. **Transport:** WebRTC (UDP/SRTP) + embedded HTTP/WebSocket signaling; vanilla HTML5/JS client.
7. **Core Tenets:** Zero-copy VRAM pipeline · drop frames over buffering (SPSC depth 1–2) · >80% shared core · runtime GPU probing (`NVENC` → `VA-API`/`AMF`/`QSV` → `libx264`).
8. **v1 Deferred (Keep Hooks):** Input injection (reserve WebRTC DataChannel) and virtual extended display (`DisplayTarget` handle). LAN only (no TURN).

## Test & Quality Gates (Mandatory Per Phase)
- Implement **one phase per branch/PR** per `documentations/ghostdmi_phased_execution_plan.tex`. Never mark a phase done until all cumulative gates pass:
  - **Unit + Integration:** `ctest --preset linux-debug -L "unit|integration" --output-on-failure`
  - **Sanitizers:** `ctest --preset linux-asan -L "unit|sanitizer"` and `ctest --preset linux-tsan -L "unit|sanitizer"`
  - **E2E (Phase 3+):** `ctest --preset linux-debug -L "e2e"`
- Every OS adapter must expose a headless fake in `tests/fakes/` and keep >80% code in `src/core`, `src/codec`, `src/net`.
- Verify zero hard-linked proprietary GPU libraries (`readelf -d` has no `libcuda`/`libnvidia-encode`).

## Tooling & Environment Gotchas
- **LaTeX compiler:** `tectonic` on `PATH` (typically `~/.local/bin/tectonic`). `tex_to_pdf.py` patches LuaTeX-only `babel` directives in a temp copy so `tectonic` succeeds.
- **Rebuild PDFs:** `python3 documentations/code/tex_to_pdf.py` after editing any `.tex` file.
- **Git SSH:** Remote pushes/fetches require network access outside strict sandboxes.
- **Dependencies:** `libopus` pkg-config module is `opus`; `libdatachannel` uses `PREFER_SYSTEM_LIB=OFF` (bundled `plog`/`usrsctp`/`libjuice`/`libsrtp`). OpenSSL 4.x returns `const X509_NAME*` from `X509_get_subject_name()`.
- **FFmpeg 63 (`libavcodec` 63.24.100):** `FF_PROFILE_H264_*` is replaced by `AV_PROFILE_H264_*`; use `AV_FRAME_FLAG_KEY` over `key_frame`. Both `libx264` and `h264_nvenc` emit SPS `42c02a` (CB), `4d402a` (Main), `64002a` (High) for L4.2 — `MatchesProfileLevelId()` validates `profile_idc`/`level_idc` + RFC 6184 constraint flags.
- **Telemetry / Soak:** `SyntheticVideoCapture` implements `LastCaptureWorkUs()` so `capture_ms` excludes 60 Hz pacing sleep; live `PipeWireVideoCapture` still uses `AcquireFrame` wall time until wired. `FFmpegVideoEncoder::SetBitrate()` updates `h264_nvenc` in-place and re-opens `libx264`/`VA-API` seamlessly. `benchmark_latency.py` runs `/metrics` + `VmRSS` smoke without Playwright (exits 77 only with `--require-browser`).
- **TSan (`libdatachannel` v0.25.0):** `synchronized_stored_callback` is suppressed narrowly in `cmake/tsan_suppressions.txt`. Live DTLS+SCTP loopback tests (`WebRtcLoopbackTest`, `Phase5FaultInjectionTest`) hit uninstrumented OpenSSL 4.x (`libcrypto.so.4+0x233b37`) and bundled `usrsctp` (`sctp_output.c:7584`) — zero races in GHostDMI code; do NOT broaden suppressions silently.
- **`libjuice` loopback:** `libdatachannel` skips `127.0.0.1` unless `rtc::Configuration::bindAddress = "127.0.0.1"` is explicitly set (`SignalingServer` forwards non-`0.0.0.0` `--bind` into `WebRtcTransportConfig::bind_address`).
- **E2E (`Playwright`):** Arch `python-playwright` + Chromium installed (`ghostdmi_e2e_webrtc` passes in ~3.5 s). Headless Chromium requires `--disable-features=WebRtcHideLocalIpsWithMdns` for loopback `recvonly` WebRTC. In `benchmark_latency.py`, cold NVENC first-frame warmup drops happen in `t=0..1s` (0 drops steady state); co-located Chromium decode raises `h264_nvenc` `encode_ms_p95` (~9 ms vs 5.3 ms standalone HIL).
- **Linux capture deps / sandbox:** `libpipewire-0.3` 1.6.12, `libspa-0.2` 0.2, `libsystemd` 262 (`sd-bus`), `libdrm` 2.4.134. Build SPA pods with `spa_pod_builder_push_choice` (no C99 compound literals under `-Wpedantic`). Allow `framerate` `min=0/1` (Wayland portals emit variable `0/1`). Audio needs sample-accurate `pts_us` + burst headroom (`kAudioQueueCapacity=12`, `kMaxPendingAudioFrames=16`) for 1024–2048 sample quanta; client sets `playoutDelayHint`/`jitterBufferTarget=0`. `FFmpegVideoEncoder` imports `AV_PIX_FMT_DRM_PRIME` -> `h264_vaapi` (`libavutil/hwcontext_drm.h` under `#ifdef __linux__`); `h264_nvenc`/`libx264` trigger SHM fallback. In sandboxes `$XDG_RUNTIME_DIR` (`/run/user/$UID`) is unmounted, so `ghostdmi_pipewire_audio_loopback` & `ghostdmi_linux_capture_hil` skip (exit `77`).
- **Firewall (`ufw`):** Active on dev host; use `scripts/linux/ghostdmi-firewall.sh` (or `run-with-firewall.sh`) to open/close `GHOSTDMI-MANAGED` LAN-only rules for `8080`/`8443` TCP and `50000:50031` UDP. Never run `sudo` inside the C++ daemon.
- **Windows capture seam:** Pure `ghostdmi_platform_windows_core` (`dxgi_cursor_compositor`, `dxgi_display_selector`, `dxgi_recovery_state`, `wasapi_resampler`) builds/tests on Linux & Windows; COM/DXGI/D3D11/WASAPI (`d3d11`, `dxgi`, `ole32`, `propsys`, `avrt`, `uuid`) are `WIN32`-gated. `FFmpegVideoEncoder` checks `IsD3D11VendorCompatibleWithBackend()` before `AV_HWDEVICE_TYPE_D3D11VA` (prevents `amdxx64.dll` AV on dual-GPU AMD-iGPU+NVIDIA-dGPU laptops), uses `ID3D11Multithread` locking, and reopens NV12 seamlessly on fallback. `DxgiVideoCapture` composites HW cursor (`COLOR`/`MASKED_COLOR`/`MONOCHROME`) and caches desktop frames for mouse-only updates. MSVC builds need `NOMINMAX`, parenthesized `(std::numeric_limits<int>::max)()`, and `<initguid.h>` before `<mmdeviceapi.h>`.

## Progress Log
- `[2026-12-25]` — Bootstrapped repo, docs (`HLD`, phased plan, test arch + `tex_to_pdf.py`), `AGENTS.md`, and **Phase 0** (`a2ca022`, webOS validated).
- `[2026-12-25]` `3d70387` — **Phase 1** merged (PR #2): `src/core/`, `tests/fakes/`, `scripts/linux/` (26/26 CTest).
- `[2026-12-25]` `c19e5cc` — **Phase 2** merged (PR #3): `src/codec/`, HW prober, linkage audit (51/51 + NVENC HIL).
- `[2026-12-25]` `155af18` — **Phase 3** merged (PR #4): `src/net/`, `web/`, `--synthetic` daemon, E2E (69/69).
- `[2026-12-25]` `87e2aa1` — **Phase 4** merged (PR #5): `src/platform/linux/` Portal + PipeWire DMA-BUF/Audio.
- `[2026-12-26]` `04111f8` — **Phase 5** merged (PR #6): `/metrics`, `LatencyHistogram`, `BitrateController`, `benchmark_latency.py`.
- `[2026-12-28]` `6beb230` — **Phase 6** merged (PR #7, `3fb7854` README polish): Windows DXGI/WASAPI, dual-GPU guard, cursor compositor, port fallback, multi-subnet firewall.
- `[2026-12-31]` — **Phase 7** (`phase-7-packaging-ci-release`): `COMPONENT ghostdmi` install, `packaging/{linux,windows}/` (`linuxdeploy` in `release.yml`), `.github/workflows/{ci,release}.yml`, `ghostdmi_firewall_scripts`, `LICENSE` (MIT), loopback Host Control UI (`ghostdmi --ui`, `pkexec` firewall card, pairing token display + toggles, `EnumerateDxgiDisplays()`), pairing-token auth + CSWSH `Origin` check + takeover guard, split `signaling_{socket,http,server}`, drop->IDR recovery, truthful `zero_copy_active`, `HLD.tex` measured-vs-target update.

## LG webOS Phase 0 Findings
- **TLS / Signaling:** Self-signed HTTPS/WSS (`:8443`) works after accepting the TV browser cert prompt. *(Confirm whether plain HTTP/WS `:8080` also works when locking Phase 3 signaling defaults.)*
- **H.264 `profile-level-id`:** `42e02a`, `42e028`, `4d002a`, and **`64002a` all work** once the encoded SPS matches the SDP `fmtp`! Initial `64002a` black-screen/no-audio failure was caused by `libx264` `preset=ultrafast` disabling `cabac`/`8x8dct` and silently emitting `42c02a` under a `64002a` SDP offer. Fix verified in `spikes/webos_webrtc_probe/` (`x264-params` + `auto` multi-profile SDP fallback).
- **Phase 2/3 Guardrail:** Always assert encoded SPS `nal[1..3]` matches negotiated SDP `profile-level-id` and offer fallback profiles (`64002a` → `4d002a` → `42e02a`) in WebRTC SDP. **Phase 3 (`WebRtcTransport`) must wire `rtc::Configuration::portRangeBegin`/`portRangeEnd` to `NetworkConfig` (`50000–50031`) and reject non-LAN peers when `lan_only == true`.**
- **Audio & Recovery:** 48 kHz stereo Opus plays cleanly; page reload/reconnect cleans up and recovers without restarting the probe. LG webOS answers `64001f` (High L3.1 send cap) under `level-asymmetry-allowed=1` to our `64002a` offer while `H264ProfileFromLevelId` selects `kHigh` L4.2; keep `disableAutoNegotiation = true` in `BuildRtcConfiguration()`.

## Current State & Next Steps
- **Done:** Docs, Phases 0–6 merged (`3fb7854`), and Phase 7 (`phase-7-packaging-ci-release`, Linux unit/integration/E2E/ASan/TSan/HIL/install/`AppDir` stage gates passed).
- **Next:** Review/merge Phase 7 PR; verify GitHub Actions CI (`linux-*` + `windows-msvc`), clean Ubuntu/Fedora AppImage run, Flatpak online build, and physical Windows ZIP/HIL smoke before tagging `v0.1.0`.

## Maintenance Rules for Agents
- Keep this file **under ~100 lines**; summarize/prune stale details instead of appending endlessly.
- Update **Progress Log**, **Current State & Next Steps**, **File Map**, and **Locked-In Architectural Decisions** after each completed phase.