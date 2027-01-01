# Install

You can install GHostDMI from prebuilt `v0.1.0` release archives, build a Linux Flatpak, or compile directly from source.

## Prebuilt Releases (`v0.1.0`)

Download the latest release from [GitHub Releases](https://github.com/Sathyanarayanaa-T/GHostDMI/releases/latest). Launching `ghostdmi` (or `llgss` on `v0.1.0`) with no arguments opens the local **Host Control UI** at `http://127.0.0.1:18080/` in your default browser.

!!! note "Rename note (`v0.1.0`)"
    The project was renamed from **LLGSS** to **GHostDMI**. Existing `v0.1.0` release archives on GitHub still use `llgss-0.1.0-*` filenames and `llgss.exe`; future releases and source builds use `ghostdmi-<version>-*` and `ghostdmi.exe`.

=== "Linux (AppImage)"

    !!! warning "System Requirement (`GLIBC_2.38+`)"
        Release AppImages are built on Ubuntu 24.04 and require **`GLIBC_2.38+`**. **Ubuntu 22.04 (`GLIBC_2.35`) and older distributions cannot run the prebuilt AppImage** — use the [Flatpak](#linux-flatpak-alternative) or [build from source](#build-from-source) instead.

    1. Download `llgss-0.1.0-x86_64.AppImage` and `SHA256SUMS.txt` into `~/Applications`:

        ```bash
        mkdir -p ~/Applications && cd ~/Applications
        curl -fSLO https://github.com/Sathyanarayanaa-T/GHostDMI/releases/download/v0.1.0/llgss-0.1.0-x86_64.AppImage
        curl -fSLO https://github.com/Sathyanarayanaa-T/GHostDMI/releases/download/v0.1.0/SHA256SUMS.txt
        sha256sum -c --ignore-missing SHA256SUMS.txt
        chmod +x llgss-0.1.0-x86_64.AppImage
        ```

        If you have the GitHub CLI installed, you can download both files with:

        ```bash
        gh release download v0.1.0 -R Sathyanarayanaa-T/GHostDMI \
          -p "llgss-0.1.0-x86_64.AppImage" -p "SHA256SUMS.txt"
        ```

    2. Launch the Host Control UI:

        ```bash
        ./llgss-0.1.0-x86_64.AppImage
        ```

        **Distros without `fuse2` (including Arch / CachyOS):** AppImage runtime mounting requires `libfuse.so.2`. Either run without installing anything extra:

        ```bash
        ./llgss-0.1.0-x86_64.AppImage --appimage-extract-and-run
        ```

        or install `fuse2` so direct execution and double-clicking work:

        ```bash
        # Arch / CachyOS
        sudo pacman -S fuse2
        ```

        !!! note "Runtime Libraries"
            The AppImage bundles FFmpeg, Opus, and OpenSSL while keeping host GPU/driver libraries from your OS so `h264_nvenc` and `h264_vaapi` use your native drivers. Release AppImages are built on Ubuntu 24.04 (`GLIBC_2.38+`).

    3. *(Optional)* Add an application launcher entry:

        ```bash
        mkdir -p ~/.local/share/applications ~/.local/share/icons/hicolor/scalable/apps
        cat > ~/.local/share/applications/ghostdmi.desktop <<EOF
        [Desktop Entry]
        Type=Application
        Name=GHostDMI
        GenericName=Possess your TV.
        Comment=Self-hosted WebRTC desktop streamer for LG webOS and browsers
        Exec=$HOME/Applications/llgss-0.1.0-x86_64.AppImage --ui
        Icon=ghostdmi
        Terminal=false
        Categories=AudioVideo;Network;Utility;
        Keywords=webrtc;stream;game;screen;cast;
        EOF
        update-desktop-database ~/.local/share/applications 2>/dev/null || true
        ```

        Add `--appimage-extract-and-run` before `--ui` in `Exec=` if `fuse2` is not installed. You can also copy [`packaging/linux/ghostdmi.svg`](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/packaging/linux/ghostdmi.svg) to `~/.local/share/icons/hicolor/scalable/apps/ghostdmi.svg` for the icon, or manage updates with tools like Gear Lever.

    To stop GHostDMI cleanly when launched without a terminal, run `pkill -TERM ghostdmi`.

    **Linux firewall:** When `ufw` is active, open the **Firewall & LAN Access** card inside the Host Control UI to add temporary `GHOSTDMI-MANAGED` LAN-only rules via your desktop `pkexec` password prompt (removed automatically on Stop/exit). The daemon never runs as root.

=== "Windows (Portable ZIP)"

    !!! important "Prerequisite"
        Install the [Microsoft Visual C++ 2015–2022 Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe) if it is not already present on your PC. All other runtime DLLs (FFmpeg, Opus, OpenSSL) are bundled inside the ZIP; NVIDIA/AMD/Intel driver DLLs are loaded dynamically from Windows.

    1. Download `llgss-0.1.0-windows-x64.zip` and `SHA256SUMS.txt` from [GitHub Releases](https://github.com/Sathyanarayanaa-T/GHostDMI/releases/latest).
    2. *(Recommended)* Verify the SHA-256 checksum in PowerShell:

        ```powershell
        Get-FileHash .\llgss-0.1.0-windows-x64.zip -Algorithm SHA256
        Select-String "llgss-0.1.0-windows-x64.zip" .\SHA256SUMS.txt
        ```

    3. Right-click the ZIP and choose **Extract All...** (for example, to `C:\Apps\GHostDMI`).
    4. Double-click `llgss.exe` (`ghostdmi.exe` on future releases/source builds). It launches the Host Control UI at `http://127.0.0.1:18080/` in your default browser (a console window remains open for logs while streaming).
    5. *(Optional)* Add Start Menu and Desktop shortcuts by right-clicking `Install-Shortcut.ps1` in the extracted folder and choosing **Run with PowerShell**, or run from PowerShell:

        ```powershell
        # Start Menu shortcut
        powershell -ExecutionPolicy Bypass -File .\Install-Shortcut.ps1

        # Start Menu + Desktop shortcut
        powershell -ExecutionPolicy Bypass -File .\Install-Shortcut.ps1 -Desktop
        ```

    6. **Windows Firewall:** Use the **Firewall & LAN Access** card in the Host Control UI to open LAN-only rules via the native Windows **UAC** prompt (or copy the provided PowerShell command). If your Wi-Fi network profile is set to **Public** instead of **Private**, Windows may still block inbound connections until you switch it to **Private** in Windows Network Settings.

## Linux Flatpak (Alternative)

The least-privilege manifest at [`packaging/linux/io.github.ghostdmi.GHostDMI.yml`](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/packaging/linux/io.github.ghostdmi.GHostDMI.yml) requests only `--share=network`, `--socket=wayland`, `--filesystem=xdg-run/pipewire-0`, `--talk-name=org.freedesktop.portal.Desktop`, and `--device=dri` (no root, no `--filesystem=host`).

```bash
flatpak-builder --user --install --force-clean build/flatpak packaging/linux/io.github.ghostdmi.GHostDMI.yml
flatpak run io.github.ghostdmi.GHostDMI --ui
```

Building the Flatpak requires network access to download `org.freedesktop.Platform` / `org.freedesktop.Sdk` `24.08`, `org.freedesktop.Platform.ffmpeg-full`, and CMake `FetchContent` sources.

## Build from Source

`libdatachannel` (`v0.25.0`, bundled `libjuice`/`libsrtp`/`usrsctp`/`plog`) and GoogleTest (`v1.18.0`) are fetched automatically via CMake `FetchContent` on the first configure (requires internet access).

### Linux

**Required tools and libraries:**

- CMake >= 3.24, Ninja, `pkg-config`, C++20 compiler (`g++` or `clang++`), Git, OpenSSL
- FFmpeg (`libavcodec`, `libavutil`, `libswscale`, `libswresample`)
- `libopus` (`opus`), `libpipewire-0.3`, `libspa-0.2`, `libsystemd` (`sd-bus`), `libdrm`
- Optional: `binutils` (`readelf` for linkage audits), `pactl` (PipeWire audio loopback test), `python3` + `playwright` (Chromium E2E tests; e.g. `sudo pacman -S python-playwright && playwright install chromium`), `tectonic` (rebuilding doc PDFs)

=== "Arch / CachyOS"

    ```bash
    sudo pacman -S --needed base-devel cmake ninja pkgconf git openssl ffmpeg opus pipewire libdrm systemd binutils
    ```

=== "Fedora"

    ```bash
    sudo dnf install -y gcc-c++ cmake ninja-build pkgconf-pkg-config git openssl-devel ffmpeg-free-devel opus-devel pipewire-devel libdrm-devel systemd-devel binutils
    ```

=== "Ubuntu / Debian"

    ```bash
    sudo apt update && sudo apt install -y build-essential cmake ninja-build pkg-config git libssl-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev libopus-dev libpipewire-0.3-dev libspa-0.2-dev libdrm-dev libsystemd-dev binutils
    ```

**Clone and build:**

```bash
git clone https://github.com/Sathyanarayanaa-T/GHostDMI.git
cd GHostDMI

cmake --preset linux-release
cmake --build --preset linux-release
```

*(Optional)* Install into a self-contained prefix (`<prefix>/bin/ghostdmi`, `<prefix>/share/ghostdmi/web/`, firewall scripts, and docs):

```bash
cmake --install build/linux-release --prefix ~/.local --component ghostdmi
```

### Windows

**Required tools and libraries (Windows 10 / 11):**

- Visual Studio 2022 (or Build Tools) with **Desktop development with C++** (MSVC v143+, Windows 10/11 SDK)
- CMake >= 3.24, Ninja, and Git
- FFmpeg (`libavcodec`, `libavutil`, `libswscale`, `libswresample`), `libopus`, and OpenSSL (recommended via `vcpkg`)
- System libraries linked automatically: `d3d11`, `dxgi`, `ole32`, `propsys`, `avrt`, `uuid`, `ws2_32`, `iphlpapi`

**Install dependencies via `vcpkg` (PowerShell):**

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

Alternatively, provide prebuilt archives and set `FFMPEG_ROOT`, `OPUS_ROOT`, and `OPENSSL_ROOT_DIR` before configuring.

**Clone and build (Developer PowerShell for VS 2022):**

```powershell
git clone https://github.com/Sathyanarayanaa-T/GHostDMI.git
cd GHostDMI

cmake --preset windows-msvc-release -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build --preset windows-msvc-release
```

If Windows reports missing DLLs at runtime when launching straight from `build\windows-msvc-release\`, prepend the `vcpkg` `bin` folder to `PATH`:

```powershell
$env:PATH = "C:\vcpkg\installed\x64-windows\bin;$env:PATH"
```

### CMake Presets

See [`CMakePresets.json`](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/CMakePresets.json) for full definitions:

| Preset | Purpose |
| --- | --- |
| `linux-release` | Optimized Linux streaming binary + HIL benchmark tests |
| `linux-debug` | Debug build for unit, integration, and E2E tests |
| `linux-asan` | Debug build with AddressSanitizer + UBSan + leak detection |
| `linux-tsan` | Debug build with ThreadSanitizer ([`cmake/tsan_suppressions.txt`](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/cmake/tsan_suppressions.txt)) |
| `windows-msvc-release` | Optimized Windows streaming binary + DXGI/WASAPI HIL test |
| `windows-msvc-debug` | Debug Windows build for unit and integration tests |
