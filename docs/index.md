---
hide:
  - navigation
  - toc
---

<div class="ghd-hero" markdown="0">
  <img class="ghd-hero-logo" src="assets/ghostdmi.png" alt="GHostDMI logo" width="96" height="96">
  <a class="ghd-pill" href="how-it-works/">
    v0.1.0 &middot; Open Source &middot; LAN WebRTC &middot; View only in v1 &rarr;
  </a>
  <h1>Possess your TV.</h1>
  <p class="ghd-hero-sub">
    <strong>GHostDMI</strong> is a native C++20 daemon that captures 1080p60 video and 48 kHz stereo audio on Linux or Windows and streams over your LAN to an LG webOS TV browser via WebRTC. Observed glass-to-glass latency today is <strong>~100&ndash;150 ms</strong> (design goal: under 40 ms). View only for now &mdash; input injection is deferred to v2.
  </p>
  <div class="ghd-actions">
    <a class="ghd-btn ghd-btn-primary" href="install/">Get Started</a>
    <a class="ghd-btn ghd-btn-secondary" href="how-it-works/">How It Works</a>
  </div>
</div>

<div class="ghd-bento" markdown="0">
  <div class="ghd-card">
    <h3>Host Control UI</h3>
    <p>Launch with zero arguments to open the loopback-only control panel at <code>127.0.0.1:18080</code>.</p>
    <div class="ghd-kv">
      <div class="ghd-kv-row"><span>Video</span><code>1080p @ 60 FPS NV12</code></div>
      <div class="ghd-kv-row"><span>Encoder</span><code>NVENC / VA-API / AMF / QSV / x264</code></div>
      <div class="ghd-kv-row"><span>Audio</span><code>Opus 48 kHz stereo, 128 kbps</code></div>
      <div class="ghd-kv-row"><span>Profile</span><code>64002a &rarr; 4d002a &rarr; 42e02a</code></div>
    </div>
  </div>

  <div class="ghd-card">
    <h3>Latency Snapshot</h3>
    <p>Standalone <code>h264_nvenc</code> HIL hits 3.08&ndash;3.57 ms; end-to-end sits around ~100&ndash;150 ms today.</p>
    <div class="ghd-bars" aria-label="Latency comparison bars">
      <div class="ghd-bar-col">
        <div class="ghd-bar" style="height: 16%"></div>
        <span class="ghd-bar-label">Cap</span>
      </div>
      <div class="ghd-bar-col">
        <div class="ghd-bar" style="height: 8%"></div>
        <span class="ghd-bar-label">Enc</span>
      </div>
      <div class="ghd-bar-col">
        <div class="ghd-bar lo" style="height: 4%"></div>
        <span class="ghd-bar-label">Pkt</span>
      </div>
      <div class="ghd-bar-col">
        <div class="ghd-bar" style="height: 30%"></div>
        <span class="ghd-bar-label">Goal</span>
      </div>
      <div class="ghd-bar-col">
        <div class="ghd-bar hi" style="height: 92%"></div>
        <span class="ghd-bar-label">Now</span>
      </div>
    </div>
    <div class="ghd-chip-row">
      <span class="ghd-chip">Goal: 23.5&ndash;40.5 ms</span>
      <span class="ghd-chip">Observed: ~100&ndash;150 ms</span>
    </div>
  </div>

  <div class="ghd-card">
    <h3>Quick Launch</h3>
    <p>Prebuilt <code>v0.1.0</code> binaries are on GitHub Releases. Linux AppImage requires <code>GLIBC_2.38+</code> (Ubuntu 24.04+; Ubuntu 22.04 unsupported).</p>
    <div class="ghd-code-mini"># Linux (add --appimage-extract-and-run if no fuse2)
chmod +x llgss-0.1.0-x86_64.AppImage
./llgss-0.1.0-x86_64.AppImage

# Windows (install VC++ 2015-2022 x64 first)
.\llgss.exe</div>
  </div>

  <div class="ghd-card">
    <h3>Security Defaults</h3>
    <p>Native binaries with no Docker, no GStreamer, no monolithic <code>libwebrtc</code>, and no hard-linked proprietary GPU libraries.</p>
    <div class="ghd-chip-row">
      <span class="ghd-chip">Unprivileged daemon</span>
      <span class="ghd-chip">LAN-only default</span>
      <span class="ghd-chip">Pairing token</span>
      <span class="ghd-chip">CSWSH Origin check</span>
      <span class="ghd-chip">CSRF + CSP UI</span>
      <span class="ghd-chip">Zero CUDA hard-link</span>
    </div>
  </div>

  <div class="ghd-card">
    <h3>Connect Your TV</h3>
    <p>Open the displayed <code>https://&lt;your-lan-ip&gt;:8443/?token=...</code> URL on LG webOS and enable <strong>Game Mode</strong>.</p>
    <div class="ghd-kv">
      <div class="ghd-kv-row"><span>Stats HUD</span><code>m</code></div>
      <div class="ghd-kv-row"><span>Unlock Audio</span><code>Space / Enter</code></div>
      <div class="ghd-kv-row"><span>Force Recovery</span><code>Keyframe (IDR)</code></div>
      <div class="ghd-kv-row"><span>Input Injection</span><code>Deferred to v2</code></div>
    </div>
  </div>

  <div class="ghd-card">
    <h3>Documentation</h3>
    <div class="ghd-link-list">
      <a href="how-it-works/"><span>How It Works</span><span>&rarr;</span></a>
      <a href="install/"><span>Installation</span><span>&rarr;</span></a>
      <a href="usage/"><span>Usage &amp; CLI</span><span>&rarr;</span></a>
      <a href="troubleshooting/"><span>Troubleshooting</span><span>&rarr;</span></a>
      <a href="architecture/"><span>Security &amp; Architecture</span><span>&rarr;</span></a>
      <a href="testing/"><span>Testing &amp; Packaging</span><span>&rarr;</span></a>
    </div>
  </div>
</div>

!!! info "About the `v0.1.0` rename"
    The project was renamed from **LLGSS** to **GHostDMI**. Existing `v0.1.0` release files on GitHub still use the `llgss-0.1.0-*` filenames; future releases will publish `ghostdmi-<version>-*`.
