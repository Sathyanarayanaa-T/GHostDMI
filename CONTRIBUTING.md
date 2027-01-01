# Contributing to GHostDMI

Contributions and bug reports are welcome. Follow these repository rules so builds, packaging, and cross-platform architecture stay clean.

## Branching & Pull Requests

1. Create a focused branch off `master` (one feature, fix, or phase per PR).
2. Keep commits concise and scoped to the task.
3. Open a pull request against `master`; GitHub Actions ([`.github/workflows/ci.yml`](.github/workflows/ci.yml)) runs Linux and Windows checks on every PR.

## Architecture & Security Rules

- **OS-header boundary:** Keep platform-specific headers (`pipewire`, `spa`, `systemd`, `drm`, `d3d11`, `dxgi`, `mmdeviceapi`, etc.) inside `src/platform/`.
- **Shared core:** Keep >80% of the codebase in `src/core/`, `src/codec/`, and `src/net/`. Every new OS adapter should have a headless fake in `tests/fakes/`.
- **No hard-linked proprietary GPU libraries:** Never link directly against `libcuda`, `libnvidia-encode`, or `libnvcuvid` (enforced on Linux via [`cmake/CheckNoProprietaryLinkage.cmake`](cmake/CheckNoProprietaryLinkage.cmake) using `readelf -d`). Windows packaging similarly rejects `nvcuda.dll`, `nvEncodeAPI*.dll`, and `nvcuvid.dll`.
- **No `sudo` in the daemon:** Firewall operations must stay behind user-initiated `pkexec` (Linux `ufw`), UAC (Windows `netsh`), or the helper scripts in `scripts/linux/`.
- **Hygiene:** Never commit personal paths, usernames, UIDs, secrets, or real LAN IPs. Use generic examples such as `192.168.1.0/24` and `<your-lan-ip>`.

## Required Local Test Gates

Run the relevant CTest gates before opening a PR:

```bash
# Unit + Integration + linkage audit + firewall script checks
cmake --preset linux-debug && cmake --build --preset linux-debug
ctest --preset linux-debug -L "unit|integration" --output-on-failure

# AddressSanitizer + UBSan + leak detection
cmake --preset linux-asan && cmake --build --preset linux-asan
ctest --preset linux-asan -L "unit|sanitizer" --output-on-failure

# ThreadSanitizer (do not broaden cmake/tsan_suppressions.txt silently)
cmake --preset linux-tsan && cmake --build --preset linux-tsan
ctest --preset linux-tsan -L "unit|sanitizer" --output-on-failure

# Headless Chromium E2E (viewer + Control UI) + /metrics smoke
ctest --preset linux-debug -L "e2e" --output-on-failure
```

When hardware and an active desktop session are available, also run:

```bash
cmake --preset linux-release && cmake --build --preset linux-release
ctest --preset linux-release -L "hil" --output-on-failure
```

See [docs/testing.md](docs/testing.md) for Windows MSVC test commands, skip notes, and the 30-minute soak harness.

## Updating Documentation

- **User docs (`docs/` and `mkdocs.yml`):** Preview or validate with `mkdocs build --strict` (requires `mkdocs-material`). Do not use relative links escaping `docs/` inside `docs/*.md`; link to root repo files using full GitHub URLs.
- **Design docs (`documentations/*.tex`):** Keep existing `.tex` and `.pdf` files in sync by running:

```bash
python3 documentations/code/tex_to_pdf.py
```

## Community & Security

- Code of Conduct: [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md)
- Security vulnerabilities (private reporting): [SECURITY.md](SECURITY.md)
- Third-party binary notices: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)
- Release history: [CHANGELOG.md](CHANGELOG.md)

## License

By contributing to GHostDMI, you agree that your contributions will be licensed under the **MIT License** — see [LICENSE](LICENSE).
