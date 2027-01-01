#!/usr/bin/env bash
# Stage and optionally package a portable Linux AppImage for GHostDMI.
#
# Built on Ubuntu 24.04 (glibc 2.38+). Never bundles libcuda, libnvidia-encode,
# or libnvcuvid. Bundles LICENSE, THIRD_PARTY_NOTICES.md, licenses/, and a
# generated SOURCE_OFFER.txt (GPL-3.0-or-later written offer + library inventory).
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

write_source_offer() {
    local doc_dir="$1"
    local commit_sha build_date offer_file
    commit_sha="$(git -C "${REPO_ROOT}" rev-parse HEAD 2>/dev/null || echo "unknown")"
    build_date="$(date -u +"%Y-%m-%dT%H:%M:%SZ")"
    offer_file="${doc_dir}/SOURCE_OFFER.txt"

    {
        echo "GHostDMI ${VERSION} (Linux x86_64 AppImage) - License & Corresponding Source Offer"
        echo "=================================================================================="
        echo ""
        echo "Build Date (UTC): ${build_date}"
        echo "GHostDMI Commit : ${commit_sha}"
        echo "Repository      : https://github.com/Sathyanarayanaa-T/GHostDMI"
        echo ""
        echo "Licensing Summary"
        echo "-----------------"
        echo "GHostDMI's own source code is licensed under the MIT License (see LICENSE)."
        echo "Prebuilt Linux AppImages bundle system FFmpeg/codec libraries (which may"
        echo "include GPL components such as libx264) alongside Apache-2.0 OpenSSL,"
        echo "BSD-3-Clause libopus, and MPL-2.0 libdatachannel. Accordingly, this"
        echo "AppImage distribution as a whole is conveyed under the GNU General Public"
        echo "License v3.0 or later (licenses/GPL-3.0-or-later.txt)."
        echo ""
        echo "Written Offer for Corresponding Source (GPLv3 Section 6(b))"
        echo "-----------------------------------------------------------"
        echo "For at least three (3) years from the release date of this AppImage, the"
        echo "complete corresponding source code for GHostDMI and all bundled GPL/LGPL"
        echo "components listed below will be provided at no charge beyond reasonable"
        echo "distribution cost by opening a request at:"
        echo "  https://github.com/Sathyanarayanaa-T/GHostDMI/issues"
        echo ""
        echo "Upstream Source Repositories"
        echo "----------------------------"
        echo "- GHostDMI       : https://github.com/Sathyanarayanaa-T/GHostDMI"
        echo "- libdatachannel : https://github.com/paullouisageneau/libdatachannel (tag v0.25.0)"
        echo "- FFmpeg / x264 / OpenSSL / Opus : see host distro source packages below"
        echo ""
        echo "Bundled Shared Libraries (usr/lib)"
        echo "----------------------------------"
        if [[ -d "${APPDIR}/usr/lib" ]]; then
            find "${APPDIR}/usr/lib" -maxdepth 2 -type f -name '*.so*' | sort | while read -r lib; do
                local rel hash pkg_info
                rel="${lib#"${APPDIR}/"}"
                hash="$(sha256sum "${lib}" | awk '{print $1}')"
                pkg_info=""
                if command -v dpkg-query >/dev/null 2>&1; then
                    local pkg
                    pkg="$(dpkg-query -S "/usr/lib/x86_64-linux-gnu/$(basename "${lib}")" 2>/dev/null | head -n1 | cut -d: -f1 || true)"
                    if [[ -n "${pkg}" ]]; then
                        pkg_info="  [$(dpkg-query -W -f='${Package}=${Version} source=${Source}' "${pkg}" 2>/dev/null || true)]"
                    fi
                fi
                echo "${hash}  ${rel}${pkg_info}"
            done
        else
            echo "(stage-only: no shared libraries bundled by linuxdeploy)"
        fi
    } > "${offer_file}"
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
         "${APPDIR}/usr/share/icons/hicolor/scalable/apps" \
         "${APPDIR}/usr/share/doc/ghostdmi"

cmake --install "${BUILD_DIR}" --prefix "${APPDIR}/usr" --component ghostdmi

install -m 0755 "${SCRIPT_DIR}/AppRun" "${APPDIR}/AppRun"
install -m 0644 "${SCRIPT_DIR}/ghostdmi.desktop" "${APPDIR}/ghostdmi.desktop"
install -m 0644 "${SCRIPT_DIR}/ghostdmi.desktop" "${APPDIR}/usr/share/applications/ghostdmi.desktop"
install -m 0644 "${SCRIPT_DIR}/ghostdmi.svg" "${APPDIR}/ghostdmi.svg"
install -m 0644 "${SCRIPT_DIR}/ghostdmi.svg" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/ghostdmi.svg"
cp "${SCRIPT_DIR}/ghostdmi.svg" "${APPDIR}/.DirIcon"

# Stage licensing and compliance files (GPL-3.0-or-later for bundled binaries; MIT for GHostDMI source).
[[ -d "${REPO_ROOT}/licenses" ]] || die "missing repository licenses directory: ${REPO_ROOT}/licenses"
install -m 0644 "${REPO_ROOT}/LICENSE" "${APPDIR}/usr/share/doc/ghostdmi/LICENSE"
install -m 0644 "${REPO_ROOT}/THIRD_PARTY_NOTICES.md" "${APPDIR}/usr/share/doc/ghostdmi/THIRD_PARTY_NOTICES.md"
cp -r "${REPO_ROOT}/licenses" "${APPDIR}/usr/share/doc/ghostdmi/licenses"
write_source_offer "${APPDIR}/usr/share/doc/ghostdmi"

# Sanity checks for required self-contained bundle assets.
[[ -x "${APPDIR}/usr/bin/ghostdmi" ]] || die "staged binary missing: ${APPDIR}/usr/bin/ghostdmi"
[[ -f "${APPDIR}/usr/share/ghostdmi/web/index.html" ]] || die "staged web assets missing: ${APPDIR}/usr/share/ghostdmi/web/index.html"
[[ -x "${APPDIR}/usr/share/ghostdmi/ghostdmi-firewall.sh" ]] || die "staged firewall script missing: ${APPDIR}/usr/share/ghostdmi/ghostdmi-firewall.sh"
[[ -f "${APPDIR}/usr/share/doc/ghostdmi/THIRD_PARTY_NOTICES.md" ]] || die "staged THIRD_PARTY_NOTICES.md missing"
[[ -f "${APPDIR}/usr/share/doc/ghostdmi/SOURCE_OFFER.txt" ]] || die "staged SOURCE_OFFER.txt missing"
[[ -f "${APPDIR}/usr/share/doc/ghostdmi/licenses/GPL-3.0-or-later.txt" ]] || die "staged GPL-3.0-or-later.txt missing"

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
    # Populate bundled libraries first, refresh SOURCE_OFFER.txt with exact usr/lib hashes, then emit AppImage.
    APPIMAGE_EXTRACT_AND_RUN="${APPIMAGE_EXTRACT_AND_RUN:-1}" \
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
        --exclude-library "libwayland*"

    # Post-bundle sweep: refuse any forbidden proprietary GPU libraries pulled in transitively.
    if [[ -d "${APPDIR}/usr/lib" ]]; then
        if find "${APPDIR}/usr/lib" -maxdepth 2 -type f \( \
            -name 'libcuda*' -o -name 'libnvidia-encode*' -o -name 'libnvcuvid*' \
        \) | grep -q .; then
            die "forbidden proprietary GPU library found inside ${APPDIR}/usr/lib after linuxdeploy"
        fi
    fi

    # Refresh SOURCE_OFFER.txt now that linuxdeploy has populated usr/lib.
    write_source_offer "${APPDIR}/usr/share/doc/ghostdmi"

    APPIMAGE_EXTRACT_AND_RUN="${APPIMAGE_EXTRACT_AND_RUN:-1}" \
    OUTPUT="${OUTPUT}" \
    linuxdeploy --appdir "${APPDIR}" --output appimage
elif command -v appimagetool >/dev/null 2>&1; then
    echo "build-appimage: packaging with appimagetool -> ${OUTPUT}"
    mkdir -p "$(dirname "${OUTPUT}")"
    write_source_offer "${APPDIR}/usr/share/doc/ghostdmi"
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
