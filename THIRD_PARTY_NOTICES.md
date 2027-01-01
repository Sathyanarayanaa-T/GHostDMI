# Third-Party Notices

GHostDMI's own source code is licensed under the **MIT License** (see [LICENSE](LICENSE)).

Prebuilt binary distributions bundle or link third-party open-source libraries whose licenses differ from MIT. This file records what is currently included and flags open GPL compliance actions to resolve before widely promoting binary downloads.

> **Disclaimer:** This is engineering inventory documentation, not legal advice.

## Static & Build-Time Dependencies (`CMakeLists.txt`)

| Component | Version | License | Source | Notes |
| --- | --- | --- | --- | --- |
| [`libdatachannel`](https://github.com/paullouisageneau/libdatachannel) | `v0.25.0` | MPL-2.0 | `FetchContent` (static) | Built with bundled submodules (`PREFER_SYSTEM_LIB=OFF`) |
| `libjuice` (submodule) | bundled in `libdatachannel` | MPL-2.0 | `FetchContent` (static) | ICE connectivity |
| `libsrtp` (submodule) | bundled in `libdatachannel` | BSD-3-Clause | `FetchContent` (static) | SRTP encryption |
| `usrsctp` (submodule) | bundled in `libdatachannel` | BSD-3-Clause | `FetchContent` (static) | SCTP DataChannel transport |
| `plog` (submodule) | bundled in `libdatachannel` | MIT | `FetchContent` (static) | Logging |
| [`GoogleTest`](https://github.com/google/googletest) | `v1.18.0` | BSD-3-Clause | `FetchContent` (test only) | Not included in release binaries |

## Windows Portable ZIP (`v0.1.0` Inventory)

Inspected directly from the CI-built `llgss-0.1.0-windows-x64.zip` archive (built via `vcpkg` with `ffmpeg[x264,nvcodec]:x64-windows opus:x64-windows openssl:x64-windows pkgconf:x64-windows`):

| Bundled File(s) | Component | License | Risk / Action |
| --- | --- | --- | --- |
| `libx264-165.dll` | x264 | **GPL-2.0-or-later** | **GPL obligation** (see below) |
| `avcodec-63.dll`, `avdevice-63.dll`, `avfilter-12.dll`, `avformat-63.dll`, `avutil-61.dll`, `swresample-7.dll`, `swscale-10.dll` | FFmpeg (built with `x264` + `nvcodec`) | **GPL-2.0-or-later / GPL-3.0-or-later** (depending on enabled flags) | **GPL obligation** (see below) |
| `opus.dll` | libopus | BSD-3-Clause | Include copyright/license text |
| `libcrypto-3-x64.dll`, `libssl-3-x64.dll`, `legacy.dll` | OpenSSL 3.x | Apache-2.0 | Include license + notice |
| `pkgconf-8.dll` | pkgconf | ISC | Build tool DLL accidentally copied from `vcpkg` `bin/`; should be excluded from future ZIPs |

Note: NVIDIA/AMD/Intel GPU driver DLLs (`nvcuda.dll`, `nvEncodeAPI*.dll`, `nvcuvid.dll`) are **not** bundled and **not** hard-linked.

## Linux AppImage & Flatpak

- **AppImage (`ubuntu-24.04`):** Bundles FFmpeg (`libavcodec`, `libavutil`, `libswscale`, `libswresample`), `libopus`, OpenSSL (`libssl`, `libcrypto`), and transitive shared libraries pulled in by `linuxdeploy` while excluding host GPU drivers. Ubuntu's `libavcodec` packages are commonly built with GPL codecs (including `libx264`), so the resulting AppImage should be treated as carrying **GPL obligations** unless rebuilt against an LGPL-only FFmpeg.
- **Flatpak (`io.github.ghostdmi.GHostDMI.yml`):** Depends on `org.freedesktop.Platform.ffmpeg-full` (supplied separately by the user's Flatpak runtime, not bundled into the GHostDMI app tarball).
- **System libraries dynamically linked from the host OS:** `libpipewire-0.3` (MIT), `libspa-0.2` (MIT), `libsystemd` / `sd-bus` (LGPL-2.1-or-later), `libdrm` (MIT), `glibc` (LGPL-2.1-or-later).

## Action Required Before Promoting Binary Downloads

Because the current Windows ZIP explicitly ships `libx264-165.dll` alongside an FFmpeg build configured with `x264` (and Linux AppImages bundle Ubuntu's FFmpeg), distributing those prebuilt binaries triggers **GPL obligations** (notably GPL-2.0-or-later or GPL-3.0-or-later if combined with Apache-2.0 OpenSSL 3.x — note the classic **GPLv2-only vs Apache-2.0** incompatibility if any component lacks the "or later" clause!).

Choose one path before promoting prebuilt downloads broadly:

1. **LGPL-only builds (simplest license posture):** Build FFmpeg without `--enable-gpl` / `x264` (rely on hardware encoders `h264_nvenc` / `h264_vaapi` / `h264_amf` / `h264_qsv`, or OpenH264 BSD-licensed software fallback), exclude `pkgconf-8.dll` from Windows packaging, and ship license texts for FFmpeg (LGPL), OpenSSL (Apache-2.0), Opus (BSD-3-Clause), and `libdatachannel` (MPL-2.0).
2. **GPL-compliant builds:** Explicitly distribute prebuilt binaries under GPLv3+ (verify GPLv3 compatibility across every bundled library and FFmpeg configure flag), bundle full license texts (`licenses/` inside the AppImage and ZIP), and provide the corresponding source code (or written offer) for exact FFmpeg/x264/`vcpkg`/Ubuntu package versions used in each release.

Run `linuxdeploy` / `ldd` on each release AppImage and `Get-ChildItem` on each Windows ZIP during release prep to keep this inventory exact.
