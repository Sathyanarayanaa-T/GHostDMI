# Testing & Packaging

## 5-Tier CTest Pyramid

GHostDMI organizes verification across five CTest labels: `unit`, `sanitizer`, `integration`, `hil`, and `e2e`.

=== "Linux"

    ```bash
    # Unit + Integration + proprietary GPU linkage audits + firewall script checks
    cmake --preset linux-debug && cmake --build --preset linux-debug
    ctest --preset linux-debug -L "unit|integration" --output-on-failure

    # AddressSanitizer + UBSan + leak detection
    cmake --preset linux-asan && cmake --build --preset linux-asan
    ctest --preset linux-asan -L "unit|sanitizer" --output-on-failure

    # ThreadSanitizer
    cmake --preset linux-tsan && cmake --build --preset linux-tsan
    ctest --preset linux-tsan -L "unit|sanitizer" --output-on-failure

    # Headless Chromium E2E (viewer + Control UI) + /metrics smoke
    ctest --preset linux-debug -L "e2e" --output-on-failure

    # Hardware-in-the-Loop (live GPU encode <= 6.0 ms p95 + live Wayland/PipeWire capture)
    ctest --preset linux-release -L "hil" --output-on-failure
    ```

=== "Windows (Developer PowerShell for VS 2022)"

    ```powershell
    cmake --preset windows-msvc-debug -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
    cmake --build --preset windows-msvc-debug
    ctest --preset windows-msvc-debug -L "unit|integration" --output-on-failure

    cmake --preset windows-msvc-release -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
    cmake --build --preset windows-msvc-release
    ctest --preset windows-msvc-release -L "hil" --output-on-failure
    ```

### Expected Test Notes

- `ghostdmi_pipewire_audio_loopback`, `ghostdmi_linux_capture_hil`, and `ghostdmi_windows_capture_hil` skip cleanly (exit `77`) in headless environments without a live desktop/audio session.
- `ghostdmi_e2e_webrtc` and `ghostdmi_e2e_control_ui` skip cleanly (exit `77`) when Python `playwright` is not installed.
- Under `linux-tsan` with OpenSSL 4.x (`libcrypto.so.4`), `WebRtcLoopbackTest` and `Phase5FaultInjectionTest` may report upstream races in uninstrumented OpenSSL/bundled `usrsctp`; Ubuntu 24.04 CI (OpenSSL 3.0) runs cleanly with zero races in GHostDMI code.

## Latency Benchmark & 30-Minute Soak

`tests/e2e/benchmark_latency.py` polls `/metrics` and `VmRSS` over time, optionally driving a headless Playwright Chromium viewer:

```bash
# Managed synthetic soak (launches ghostdmi --synthetic + Playwright Chromium)
python3 tests/e2e/benchmark_latency.py \
  --binary ./build/linux-release/ghostdmi \
  --web-dir ./web \
  --no-auth \
  --duration-sec 1800 \
  --require-browser \
  --report-json /tmp/ghostdmi_soak_report.json

# Attach to an already-running daemon
python3 tests/e2e/benchmark_latency.py \
  --url http://127.0.0.1:8080 \
  --pid $(pgrep -x ghostdmi) \
  --duration-sec 1800 \
  --report-json /tmp/ghostdmi_live_soak_report.json
```

## Build Packages Locally

=== "Linux (AppImage)"

    ```bash
    # Stage AppDir and run readelf linkage audit
    ./packaging/linux/build-appimage.sh --build-dir build/linux-release --skip-build --stage-only

    # Build AppImage + .sha256 (requires linuxdeploy or appimagetool on PATH)
    ./packaging/linux/build-appimage.sh --build-dir build/linux-release --skip-build
    ```

=== "Windows (Portable ZIP)"

    ```powershell
    # Build portable ZIP + .sha256 (includes Install-Shortcut.ps1)
    powershell -ExecutionPolicy Bypass -File .\packaging\windows\package-windows.ps1 `
      -BuildDir .\build\windows-msvc-release `
      -DllDir C:\vcpkg\installed\x64-windows\bin `
      -OutDir .\dist
    ```

## CI & Release Workflows

- **CI ([`.github/workflows/ci.yml`](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/.github/workflows/ci.yml)):** Runs on every push to `master`, pull request, and `workflow_call` from `release.yml` — `firewall-script-check`, `linux-debug` (unit/integration/E2E/linkage audit), `linux-asan`, `linux-tsan`, `linux-release-stage` (install + `AppDir --stage-only` + `/tmp` smoke test), and `windows-msvc` (Debug tests + Release portable ZIP artifact).
- **Releases ([`.github/workflows/release.yml`](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/.github/workflows/release.yml)):** Triggered by pushing a `v*` tag (or manual `workflow_dispatch` with optional `dry_run=true`). Validates semver tag/version (refusing branch names like `master`), runs the full CI suite before building, downloads pinned `linuxdeploy` (`1-alpha-20251107-1`) with SHA-256 verification, and publishes `ghostdmi-<version>-x86_64.AppImage`, `ghostdmi-<version>-windows-x64.zip`, and unified `SHA256SUMS.txt`.
- **Docs ([`.github/workflows/docs.yml`](https://github.com/Sathyanarayanaa-T/GHostDMI/blob/master/.github/workflows/docs.yml)):** Runs `mkdocs build --strict` with pinned `mkdocs-material==9.8.3` on pull requests and pushes to `master` touching `docs/**`, `mkdocs.yml`, or the workflow file (plus manual `workflow_dispatch`), deploying to GitHub Pages only on non-PR runs.

All workflow actions are SHA-pinned to Node 24-compatible (or composite) releases; Windows MSVC setup uses a built-in `vswhere.exe` / `vcvars64.bat` PowerShell step instead of a third-party action.
