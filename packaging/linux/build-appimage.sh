#!/usr/bin/env bash
# Stage and optionally package a portable Linux AppImage for GHostDMI.
#
# Recommended glibc baseline: build release AppImages on Ubuntu 22.04 LTS
# (glibc 2.35) so the binary runs cleanly across Ubuntu LTS, Fedora, and
# Arch/CachyOS. Never bundles libcuda, libnvidia-encode, or libnvcuvid.
#
# Usage:
#   packaging/linux/build-appimage.sh [options]
#     --build-dir DIR   CMake build directory (default: build/linux-release)
#     --appdir DIR      Staging AppDir path (default: build/AppDir)
#     --output PATH     Output AppImage path (default: build/ghostdmi-<version>-x86_64.AppImage)
#     --version VER     Override version string (default: parsed from CMakeLists.txt)
#     --stage-only      Stage AppDir + run linkage audit, skip appimagetool/linuxdeploy
#     --skip-build      Skip configuring/building if --build-dir already contains ghostdmi
#     -h, --help        Show this help message
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"

BUILD_DIR="${REPO_ROOT}/build/linux-release"
APPDIR="${REPO_ROOT}/build/AppDir"
OUTPUT=""
VERSION=""
STAGE_ONLY=0
SKIP_BUILD=0

usage() {
    sed -n '2,17p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}

die() {
    echo "build-appimage: error: $*" >&2
    exit 1
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-dir)
            [[ $# -ge 2 ]] || die "--build-dir requires a value"
            BUILD_DIR="$2"
            shift 2
            ;;
        --appdir)
            [[ $# -ge 2 ]] || die "--appdir requires a value"
            APPDIR="$2"
            shift 2
            ;;
        --output)
            [[ $# -ge 2 ]] || die "--output requires a value"
            OUTPUT="$2"
            shift 2
            ;;
        --version)
            [[ $# -ge 2 ]] || die "--version requires a value"
            VERSION="$2"
            shift 2
            ;;
        --stage-only)
            STAGE_ONLY=1
            shift
            ;;
        --skip-build)
            SKIP_BUILD=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            die "unknown option '$1'"
            ;;
    esac
done

if [[ -z "${VERSION}" ]]; then
    VERSION="$(awk '
        /^project\(ghostdmi/ { in_proj=1 }
        in_proj && /VERSION[[:space:]]+[0-9]/ { print $2; exit }
    ' "${REPO_ROOT}/CMakeLists.txt")"
    [[ -n "${VERSION}" ]] || VERSION="0.1.0"
fi

if [[ -z "${OUTPUT}" ]]; then
    OUTPUT="${REPO_ROOT}/build/ghostdmi-${VERSION}-x86_64.AppImage"
fi

if (( ! SKIP_BUILD )); then
    if [[ ! -f "${BUILD_DIR}/CMakeCache.txt" ]]; then
        echo "build-appimage: configuring ${BUILD_DIR}"
        cmake --preset linux-release -B "${BUILD_DIR}"
    fi
    echo "build-appimage: building ${BUILD_DIR}"
    cmake --build "${BUILD_DIR}"
fi

[[ -x "${BUILD_DIR}/ghostdmi" ]] || die "missing built binary at ${BUILD_DIR}/ghostdmi"

echo "build-appimage: staging AppDir at ${APPDIR}"
rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/share/applications" \
         "${APPDIR}/usr/share/icons/hicolor/scalable/apps"

cmake --install "${BUILD_DIR}" --prefix "${APPDIR}/usr" --component ghostdmi

install -m 0755 "${SCRIPT_DIR}/AppRun" "${APPDIR}/AppRun"
install -m 0644 "${SCRIPT_DIR}/ghostdmi.desktop" "${APPDIR}/ghostdmi.desktop"
install -m 0644 "${SCRIPT_DIR}/ghostdmi.desktop" "${APPDIR}/usr/share/applications/ghostdmi.desktop"
install -m 0644 "${SCRIPT_DIR}/ghostdmi.svg" "${APPDIR}/ghostdmi.svg"
install -m 0644 "${SCRIPT_DIR}/ghostdmi.svg" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/ghostdmi.svg"
cp "${SCRIPT_DIR}/ghostdmi.svg" "${APPDIR}/.DirIcon"

# Sanity checks for required self-contained bundle assets.
[[ -x "${APPDIR}/usr/bin/ghostdmi" ]] || die "staged binary missing: ${APPDIR}/usr/bin/ghostdmi"
[[ -f "${APPDIR}/usr/share/ghostdmi/web/index.html" ]] || die "staged web assets missing: ${APPDIR}/usr/share/ghostdmi/web/index.html"
[[ -x "${APPDIR}/usr/share/ghostdmi/ghostdmi-firewall.sh" ]] || die "staged firewall script missing: ${APPDIR}/usr/share/ghostdmi/ghostdmi-firewall.sh"

# Enforce zero hard-linked proprietary GPU libraries.
READELF_BIN="$(command -v readelf || true)"
[[ -n "${READELF_BIN}" ]] || die "'readelf' (binutils) is required for proprietary linkage audit"
cmake -DREADELF="${READELF_BIN}" \
      -DBINARY="${APPDIR}/usr/bin/ghostdmi" \
      -P "${REPO_ROOT}/cmake/CheckNoProprietaryLinkage.cmake"

# Refuse any accidentally staged proprietary GPU libraries inside AppDir/usr/lib.
if [[ -d "${APPDIR}/usr/lib" ]]; then
    if find "${APPDIR}/usr/lib" -maxdepth 2 -type f \( \
        -name 'libcuda*' -o -name 'libnvidia-encode*' -o -name 'libnvcuvid*' \
    \) | grep -q .; then
        die "forbidden proprietary GPU library found inside ${APPDIR}/usr/lib"
    fi
fi

# Print informational glibc baseline check.
if command -v objdump >/dev/null 2>&1; then
    MAX_GLIBC="$(objdump -T "${APPDIR}/usr/bin/ghostdmi" 2>/dev/null \
        | grep -oE 'GLIBC_[0-9]+\.[0-9]+' \
        | sort -Vu | tail -n 1 || true)"
    if [[ -n "${MAX_GLIBC}" ]]; then
        echo "build-appimage: note: highest required glibc symbol is ${MAX_GLIBC}"
        echo "build-appimage: note: build release AppImages on Ubuntu 22.04 LTS (GLIBC_2.35) for widest distro compatibility"
    fi
fi

if (( STAGE_ONLY )); then
    echo "build-appimage: stage-only complete: ${APPDIR}"
    exit 0
fi

# Package AppDir using linuxdeploy (bundles non-system libs like FFmpeg/Opus) or appimagetool.
if command -v linuxdeploy >/dev/null 2>&1; then
    echo "build-appimage: packaging with linuxdeploy -> ${OUTPUT}"
    mkdir -p "$(dirname "${OUTPUT}")"
    # Keep host GPU/driver/display libraries unbundled so VA-API/Mesa/NVIDIA match the host OS.
    APPIMAGE_EXTRACT_AND_RUN="${APPIMAGE_EXTRACT_AND_RUN:-1}" \
    OUTPUT="${OUTPUT}" \
    linuxdeploy --appdir "${APPDIR}" \
        --executable "${APPDIR}/usr/bin/ghostdmi" \
        --desktop-file "${APPDIR}/ghostdmi.desktop" \
        --icon-file "${APPDIR}/ghostdmi.svg" \
        --exclude-library "libcuda*" \
        --exclude-library "libnvidia-encode*" \
        --exclude-library "libnvcuvid*" \
        --exclude-library "libdrm*" \
        --exclude-library "libEGL*" \
        --exclude-library "libGL*" \
        --exclude-library "libwayland*" \
        --output appimage

    # Post-bundle sweep: refuse any forbidden proprietary GPU libraries pulled in transitively.
    if [[ -d "${APPDIR}/usr/lib" ]]; then
        if find "${APPDIR}/usr/lib" -maxdepth 2 -type f \( \
            -name 'libcuda*' -o -name 'libnvidia-encode*' -o -name 'libnvcuvid*' \
        \) | grep -q .; then
            die "forbidden proprietary GPU library found inside ${APPDIR}/usr/lib after linuxdeploy"
        fi
    fi
elif command -v appimagetool >/dev/null 2>&1; then
    echo "build-appimage: packaging with appimagetool -> ${OUTPUT}"
    mkdir -p "$(dirname "${OUTPUT}")"
    APPIMAGE_EXTRACT_AND_RUN="${APPIMAGE_EXTRACT_AND_RUN:-1}" \
    ARCH=x86_64 \
    appimagetool "${APPDIR}" "${OUTPUT}"
else
    cat >&2 <<EOF
build-appimage: neither 'linuxdeploy' nor 'appimagetool' was found on PATH.
AppDir was staged and audited cleanly at: ${APPDIR}

To produce an AppImage manually:
  1. Download appimagetool-x86_64.AppImage (https://github.com/AppImage/appimagetool/releases)
     or linuxdeploy-x86_64.AppImage (https://github.com/linuxdeploy/linuxdeploy/releases)
  2. Re-run:
       packaging/linux/build-appimage.sh --build-dir "${BUILD_DIR}" --skip-build --output "${OUTPUT}"

Or run with --stage-only to verify layout and linkage audit without AppImage tools.
EOF
    exit 1
fi

if [[ -f "${OUTPUT}" ]]; then
    (cd "$(dirname "${OUTPUT}")" && sha256sum "$(basename "${OUTPUT}")") > "${OUTPUT}.sha256"
    echo "build-appimage: created ${OUTPUT}"
    echo "build-appimage: checksum written to ${OUTPUT}.sha256"
fi
