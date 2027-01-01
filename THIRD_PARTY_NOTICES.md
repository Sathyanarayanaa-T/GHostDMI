# Third-Party Notices & Binary Licensing

## Licensing Posture

- **GHostDMI source code:** Licensed under the **MIT License** (see [LICENSE](LICENSE)).
- **Prebuilt binary distributions (`AppImage`, `windows-x64.zip`):** Because prebuilt releases bundle GPL-licensed **FFmpeg/`x264`** alongside **Apache-2.0 OpenSSL 3.x**, **BSD-3-Clause `libopus`**, and **MPL-2.0 `libdatachannel`**, the combined binary distributions are conveyed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)** (GPLv3 is compatible with Apache-2.0, unlike GPLv2-only).

Every release packaged by `packaging/linux/build-appimage.sh` or `packaging/windows/package-windows.ps1` automatically ships:

- `LICENSE` (GHostDMI MIT source license)
- `THIRD_PARTY_NOTICES.md` (this file)
- `licenses/` (full unmodified texts of `GPL-3.0-or-later`, `GPL-2.0-or-later`, `LGPL-2.1-or-later`, `Apache-2.0`, `MPL-2.0`, and `opus-BSD-3-Clause`; plus `licenses/vcpkg/<port>/copyright` on Windows when present)
- `SOURCE_OFFER.txt` (generated at package time with GHostDMI commit SHA, exact bundled library/DLL list and SHA-256 checksums, `vcpkg`/`dpkg` versions when available, upstream source URLs, and a GPLv3 Section 6(b) written offer valid for at least 3 years)

> **Disclaimer:** This is engineering compliance documentation, not legal advice.

## Static & Build-Time Dependencies (`CMakeLists.txt`)

| Component | Version | License | Source | Notes |
| --- | --- | --- | --- | --- |
| [`libdatachannel`](https://github.com/paullouisageneau/libdatachannel) | `v0.25.0` | MPL-2.0 | `FetchContent` (static) | Built with bundled submodules (`PREFER_SYSTEM_LIB=OFF`) |
| `libjuice` (submodule) | bundled in `libdatachannel` | MPL-2.0 | `FetchContent` (static) | ICE connectivity |
| `libsrtp` (submodule) | bundled in `libdatachannel` | BSD-3-Clause | `FetchContent` (static) | SRTP encryption |
| `usrsctp` (submodule) | bundled in `libdatachannel` | BSD-3-Clause | `FetchContent` (static) | SCTP DataChannel transport |
| `plog` (submodule) | bundled in `libdatachannel` | MIT | `FetchContent` (static) | Logging |
| [`GoogleTest`](https://github.com/google/googletest) | `v1.18.0` | BSD-3-Clause | `FetchContent` (test only) | Not included in release binaries |

## Windows Portable ZIP

Built via `vcpkg` (`ffmpeg[x264,nvcodec]:x64-windows opus:x64-windows openssl:x64-windows pkgconf:x64-windows`) and packaged by [`packaging/windows/package-windows.ps1`](packaging/windows/package-windows.ps1):

| Bundled File(s) | Component | License | Notes |
| --- | --- | --- | --- |
| `libx264-165.dll` | x264 | GPL-2.0-or-later | Covered under GPL-3.0-or-later binary conveyance |
| `avcodec-63.dll`, `avdevice-63.dll`, `avfilter-12.dll`, `avformat-63.dll`, `avutil-61.dll`, `swresample-7.dll`, `swscale-10.dll` | FFmpeg (`x264` + `nvcodec`) | GPL-2.0-or-later / GPL-3.0-or-later | Covered under GPL-3.0-or-later binary conveyance |
| `opus.dll` | libopus | BSD-3-Clause | License text in `licenses/opus-BSD-3-Clause.txt` |
| `libcrypto-3-x64.dll`, `libssl-3-x64.dll`, `legacy.dll` | OpenSSL 3.x | Apache-2.0 | License text in `licenses/Apache-2.0.txt` |

Notes:

- Build-tool DLLs matching `pkgconf*.dll` (previously copied accidentally in `v0.1.0`) are now **excluded** by `package-windows.ps1`.
- Proprietary GPU driver DLLs (`nvcuda.dll`, `nvEncodeAPI*.dll`, `nvcuvid.dll`) are **never** bundled or hard-linked.

## Linux AppImage & Flatpak

- **AppImage (`ubuntu-24.04`):** Bundles FFmpeg (`libavcodec`, `libavutil`, `libswscale`, `libswresample`), `libopus`, OpenSSL (`libssl`, `libcrypto`), and transitive shared libraries pulled in by `linuxdeploy` while excluding host GPU drivers. Compliance files (`LICENSE`, `THIRD_PARTY_NOTICES.md`, `licenses/`, and `SOURCE_OFFER.txt` with `dpkg-query` source package versions) are placed under `usr/share/doc/ghostdmi/`.
- **Flatpak (`io.github.ghostdmi.GHostDMI.yml`):** Depends on `org.freedesktop.Platform.ffmpeg-full` (supplied separately by the user's Flatpak runtime, not bundled inside the GHostDMI app tarball).
- **System libraries dynamically linked from the host OS:** `libpipewire-0.3` (MIT), `libspa-0.2` (MIT), `libsystemd` / `sd-bus` (LGPL-2.1-or-later), `libdrm` (MIT), `glibc` (LGPL-2.1-or-later).

## Building Without GPL Components

If you want to distribute an LGPL-only build yourself without `x264`, configure FFmpeg without `--enable-gpl` / `libx264` (relying on hardware encoders `h264_nvenc`, `h264_vaapi`, `h264_amf`, or `h264_qsv`).

## Written Offer for Corresponding Source

For at least three (3) years from the release date of any official GHostDMI binary archive, you may request the exact corresponding source code for GHostDMI and all bundled GPL/LGPL components by opening an issue at:

https://github.com/Sathyanarayanaa-T/GHostDMI/issues
