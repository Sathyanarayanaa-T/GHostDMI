# How It Works

GHostDMI is currently **view only** — it captures your desktop video and system audio and sends them over your local network to a browser (such as the LG webOS TV browser). Remote controller, keyboard, and mouse input injection are deferred to v2.

Today, observed glass-to-glass latency is **~100–150 ms**. The design goal is **under 40 ms** (`23.5–40.5 ms`). The diagram below traces one 1080p60 video frame from capture to display, showing where memory copies happen, where old frames are dropped, and where time goes.

![GHostDMI single-frame pipeline from capture to LG webOS TV](assets/frame-pipeline.svg)

## Step-by-Step Walkthrough

### 1. Capture (Linux & Windows)
- **Linux:** An XDG Desktop Portal session grants screen capture and exposes a PipeWire video stream (`DMA-BUF` GPU handles when supported, or `MemFd`/SHM fallback) plus a PipeWire monitor sink for 48 kHz stereo audio.
- **Windows:** DXGI Desktop Duplication acquires `ID3D11Texture2D` desktop frames (and composites the hardware cursor), while WASAPI Loopback captures system audio and resamples it to 48 kHz stereo PCM.

### 2. Drop-Oldest Queues (SPSC Ring Buffers)
Between capture, encoding, and packetization, GHostDMI uses single-producer/single-consumer (SPSC) ring buffers with a depth of **1–2 frames**. If encoding or the network momentarily falls behind, old frames are **dropped rather than queued** so a temporary spike does not turn into seconds of delay.

### 3. Color Conversion & Copies (VRAM vs CPU SHM)
Encoders expect `NV12` (4:2:0) frames.
- **Zero-copy path:** On Linux `h264_vaapi` (AMD/Intel/Mesa) with `DMA-BUF`, or Windows when the capture GPU vendor matches the encoder (`D3D11`), frames stay in GPU memory.
- **Copy path (today on NVIDIA/dual-GPU/software fallback):** Because GHostDMI refuses to hard-link proprietary GPU libraries (`libcuda` / `libnvidia-encode` / `nvcuda.dll`), frames on NVIDIA Linux or mismatched dual-GPU Windows laptops fall back to a CPU `SHM`/staging copy before encoding.

### 4. Low-Latency H.264 + Opus Encoding
- **Video:** FFmpeg encodes H.264 with **0 B-frames**, **`rc-lookahead=0`**, **single-frame VBV**, **CBR 15–20 Mbps**, and **infinite GOP** (an IDR keyframe is emitted on demand when the viewer requests one via RTCP PLI or after packet drops). `HardwareProber` selects the best available encoder at runtime (`NVENC` → `VA-API`/`AMF`/`QSV` → `libx264`).
- **Profile safety:** LG webOS decodes Constrained Baseline (`42e02a`), Main (`4d002a`), and High (`64002a`) when the encoded SPS matches the SDP `profile-level-id`. GHostDMI verifies the SPS header and offers fallback profiles automatically.
- **Audio:** `libopus` encodes 48 kHz stereo audio at 128 kbps in 10 ms frames.

### 5. WebRTC Transport & Recovery
`libdatachannel` wraps H.264 and Opus into **UDP/SRTP** media packets over ports `50000–50031` (LAN only, no TURN server). The viewer's HTML5/JS client connects over embedded HTTP/WS (`:8080`) or self-signed HTTPS/WSS (`:8443`) using a per-run pairing token. When packet loss occurs, RTCP PLI triggers a fresh IDR keyframe so the picture recovers without waiting for a periodic keyframe.

### 6. TV Jitter Buffer, Decode & Scanout
The browser client sets `playoutDelayHint = 0` and `jitterBufferTarget = 0`, asking the TV to decode frames as soon as they arrive instead of smoothing them behind a large buffer. Enabling **Game Mode** on an LG TV minimizes extra image processing and panel scanout delay.

## Why Observed Latency Is ~100–150 ms Today

Standalone Linux `h264_nvenc` encoding already meets its budget (`3.08 / 3.47 / 3.57 ms` p50/p95/p99). The gap between **~100–150 ms observed** and the **23.5–40.5 ms target** comes from four places:

1. **Capture pacing:** PipeWire `AcquireFrame` wall time currently includes the ~16.7 ms 60 Hz vsync wait.
2. **CPU SHM conversion:** On NVIDIA Linux and dual-GPU Windows laptops, `RGB → NV12` runs on the CPU instead of staying inside VRAM.
3. **Network jitter:** Wi-Fi contention adds round-trip variance and forces larger receiver buffering than wired Ethernet.
4. **TV buffering & scanout:** Even with zero-delay hints, TV firmware jitter buffers and panel scanout vary by model and Game Mode settings.

See [Security & Architecture](architecture.md#target-vs-measured-latency) for the full stage-by-stage table and [Troubleshooting](troubleshooting.md) for practical ways to reduce Wi-Fi and decoding delay.
