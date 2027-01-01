## Summary

<!-- Briefly describe what this PR changes and why. -->

## Related Issue(s)

<!-- e.g. Fixes #123 -->

## Checklist

- [ ] OS-specific headers stay inside `src/platform/`
- [ ] Shared core (`src/core/`, `src/codec/`, `src/net/`) remains >80% of the codebase
- [ ] No hard-linked proprietary GPU libraries (`libcuda`, `libnvidia-encode`, `libnvcuvid`, `nvcuda.dll`, `nvEncodeAPI*.dll`)
- [ ] No `sudo` invoked inside the daemon
- [ ] No personal paths, usernames, UIDs, secrets, or real LAN IPs committed
- [ ] Docs updated if user-facing behavior, CLI flags, or packaging changed (`documentations/*.tex` rebuilt with `tex_to_pdf.py` if edited)

## Test Results

<!-- Paste which CTest presets/labels you ran (e.g. linux-debug unit/integration/e2e, linux-asan, linux-tsan, windows-msvc). -->
