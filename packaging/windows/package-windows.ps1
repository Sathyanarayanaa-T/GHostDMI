<#
.SYNOPSIS
    Package GHostDMI into a self-contained portable Windows x64 ZIP with SHA-256 checksum.

.DESCRIPTION
    Stages ghostdmi.exe, web/, README.md, LICENSE, THIRD_PARTY_NOTICES.md, licenses/,
    a generated SOURCE_OFFER.txt (GPL-3.0-or-later written offer + DLL inventory),
    and required runtime DLLs from -DllDir or vcpkg. Refuses to bundle proprietary
    NVIDIA driver DLLs (nvcuda.dll, nvEncodeAPI64.dll, nvEncodeAPI.dll, nvcuvid.dll)
    and excludes build-tool DLLs such as pkgconf*.dll.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\packaging\windows\package-windows.ps1 `
      -BuildDir .\build\windows-msvc-release `
      -DllDir C:\vcpkg\installed\x64-windows\bin
#>
[CmdletBinding()]
param(
    [string]$BuildDir = "build\windows-msvc-release",
    [string]$DllDir = "",
    [string]$OutDir = "dist",
    [string]$Version = "",
    [switch]$Build,
    [switch]$SkipRuntimeDllCheck
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path

if (-not [System.IO.Path]::IsPathRooted($BuildDir)) {
    $BuildDir = Join-Path $RepoRoot $BuildDir
}
if (-not [System.IO.Path]::IsPathRooted($OutDir)) {
    $OutDir = Join-Path $RepoRoot $OutDir
}

if ([string]::IsNullOrWhiteSpace($Version)) {
    $CMakeText = Get-Content -Path (Join-Path $RepoRoot "CMakeLists.txt") -Raw
    if ($CMakeText -match '(?s)project\(ghostdmi\s+.*?VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') {
        $Version = $Matches[1]
    } else {
        $Version = "1.0.1"
    }
}

if ($Build) {
    Write-Host "[package-windows] Building windows-msvc-release..."
    & cmake --build --preset windows-msvc-release
    if ($LASTEXITCODE -ne 0) {
        throw "CMake build failed with exit code $LASTEXITCODE"
    }
}

$ExePath = Join-Path $BuildDir "ghostdmi.exe"
if (-not (Test-Path -Path $ExePath -PathType Leaf)) {
    throw "Missing ghostdmi.exe at '$ExePath'. Build windows-msvc-release first or pass -BuildDir / -Build."
}

$WebSrc = Join-Path $RepoRoot "web"
$WebIndex = Join-Path $WebSrc "index.html"
if (-not (Test-Path -Path $WebIndex -PathType Leaf)) {
    throw "Missing web client assets at '$WebIndex'."
}

# Forbidden proprietary GPU driver DLLs (must load dynamically at runtime, never bundled/hard-linked).
$ForbiddenDllPatterns = @(
    "nvcuda.dll",
    "nvencodeapi64.dll",
    "nvencodeapi.dll",
    "nvcuvid.dll"
)

# Build-time tool DLLs accidentally placed in vcpkg bin/ (must not ship in runtime bundle).
$ExcludedToolDllRegex = '^pkgconf(-[0-9]+)?\.dll$'

# Resolve runtime DLL source directory if not explicitly supplied.
if ([string]::IsNullOrWhiteSpace($DllDir)) {
    $Candidates = @(
        (Join-Path $BuildDir "vcpkg_installed\x64-windows\bin"),
        (Join-Path $RepoRoot "vcpkg_installed\x64-windows\bin")
    )
    if ($env:VCPKG_ROOT) {
        $Candidates += (Join-Path $env:VCPKG_ROOT "installed\x64-windows\bin")
    }
    foreach ($Cand in $Candidates) {
        if (Test-Path -Path $Cand -PathType Container) {
            $DllDir = $Cand
            break
        }
    }
}

$PackageName = "ghostdmi-$Version-windows-x64"
$StageRoot = Join-Path $env:TEMP "ghostdmi-win-stage-$PID"
$StageDir = Join-Path $StageRoot $PackageName

if (Test-Path -Path $StageRoot) {
    Remove-Item -Path $StageRoot -Recurse -Force
}

try {
    New-Item -ItemType Directory -Path $StageDir -Force | Out-Null
    New-Item -ItemType Directory -Path $OutDir -Force | Out-Null

    Write-Host "[package-windows] Staging portable bundle at $StageDir"
    Copy-Item -Path $ExePath -Destination (Join-Path $StageDir "ghostdmi.exe") -Force
    Copy-Item -Path $WebSrc -Destination (Join-Path $StageDir "web") -Recurse -Force
    Copy-Item -Path (Join-Path $RepoRoot "README.md") -Destination (Join-Path $StageDir "README.md") -Force

    foreach ($DocFile in @("LICENSE", "THIRD_PARTY_NOTICES.md")) {
        $SrcDoc = Join-Path $RepoRoot $DocFile
        if (Test-Path -Path $SrcDoc -PathType Leaf) {
            Copy-Item -Path $SrcDoc -Destination (Join-Path $StageDir $DocFile) -Force
        }
    }

    $LicensesSrc = Join-Path $RepoRoot "licenses"
    if (-not (Test-Path -Path $LicensesSrc -PathType Container)) {
        throw "Missing repository licenses directory at '$LicensesSrc'."
    }
    $StageLicenses = Join-Path $StageDir "licenses"
    Copy-Item -Path $LicensesSrc -Destination $StageLicenses -Recurse -Force

    $ShortcutHelper = Join-Path $PSScriptRoot "Install-Shortcut.ps1"
    if (Test-Path -Path $ShortcutHelper -PathType Leaf) {
        Copy-Item -Path $ShortcutHelper -Destination (Join-Path $StageDir "Install-Shortcut.ps1") -Force
    }
    $IconFile = Join-Path $PSScriptRoot "ghostdmi.ico"
    if (Test-Path -Path $IconFile -PathType Leaf) {
        Copy-Item -Path $IconFile -Destination (Join-Path $StageDir "ghostdmi.ico") -Force
    }

    # Copy any runtime DLLs already placed beside ghostdmi.exe.
    Get-ChildItem -Path $BuildDir -Filter "*.dll" -File -ErrorAction SilentlyContinue | ForEach-Object {
        $Lower = $_.Name.ToLowerInvariant()
        if ($ForbiddenDllPatterns -contains $Lower) {
            throw "Refusing to bundle forbidden proprietary GPU DLL '$($_.Name)' found in '$BuildDir'."
        }
        if ($Lower -match $ExcludedToolDllRegex) {
            Write-Host "[package-windows] Skipping build-tool DLL: $($_.Name)"
            return
        }
        Copy-Item -Path $_.FullName -Destination (Join-Path $StageDir $_.Name) -Force
    }

    # Copy runtime DLLs from -DllDir / vcpkg bin (skipping build-tool DLLs, refusing GPU driver DLLs).
    $VcpkgInstalledRoot = ""
    if (-not [string]::IsNullOrWhiteSpace($DllDir)) {
        if (-not (Test-Path -Path $DllDir -PathType Container)) {
            throw "Specified -DllDir does not exist: '$DllDir'"
        }
        $VcpkgInstalledRoot = Split-Path -Path $DllDir -Parent
        Write-Host "[package-windows] Copying runtime DLLs from $DllDir"
        Get-ChildItem -Path $DllDir -Filter "*.dll" -File | ForEach-Object {
            $Lower = $_.Name.ToLowerInvariant()
            if ($ForbiddenDllPatterns -contains $Lower) {
                throw "Refusing to bundle forbidden proprietary GPU DLL '$($_.Name)' found in '$DllDir'."
            }
            if ($Lower -match $ExcludedToolDllRegex) {
                Write-Host "[package-windows] Skipping build-tool DLL: $($_.Name)"
                return
            }
            Copy-Item -Path $_.FullName -Destination (Join-Path $StageDir $_.Name) -Force
        }

        # Copy upstream vcpkg copyright notices for bundled runtime libraries when present.
        $VcpkgShare = Join-Path $VcpkgInstalledRoot "share"
        if (Test-Path -Path $VcpkgShare -PathType Container) {
            $VcpkgLicOut = Join-Path $StageLicenses "vcpkg"
            foreach ($Port in @("ffmpeg", "x264", "opus", "openssl")) {
                $PortCopyright = Join-Path $VcpkgShare "$Port\copyright"
                if (Test-Path -Path $PortCopyright -PathType Leaf) {
                    New-Item -ItemType Directory -Path (Join-Path $VcpkgLicOut $Port) -Force | Out-Null
                    Copy-Item -Path $PortCopyright -Destination (Join-Path $VcpkgLicOut "$Port\copyright") -Force
                }
            }
        }
    }

    # Generate GPL-3.0-or-later written source offer and exact DLL inventory.
    $CommitSha = (& git -C $RepoRoot rev-parse HEAD 2>$null)
    if (-not $CommitSha) { $CommitSha = "unknown" }
    $BuildDate = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ")
    $OfferLines = @(
        "GHostDMI $Version (Windows x64) - License & Corresponding Source Offer",
        "======================================================================",
        "",
        "Build Date (UTC): $BuildDate",
        "GHostDMI Commit : $CommitSha",
        "Repository      : https://github.com/Sathyanarayanaa-T/GHostDMI",
        "",
        "Licensing Summary",
        "-----------------",
        "GHostDMI's own source code is licensed under the MIT License (see LICENSE).",
        "This prebuilt binary archive bundles GPL-licensed FFmpeg/x264 alongside",
        "Apache-2.0 OpenSSL 3.x, BSD-3-Clause libopus, and MPL-2.0 libdatachannel.",
        "Accordingly, this binary distribution as a whole is conveyed under the",
        "GNU General Public License v3.0 or later (licenses/GPL-3.0-or-later.txt).",
        "",
        "Written Offer for Corresponding Source (GPLv3 Section 6(b))",
        "-----------------------------------------------------------",
        "For at least three (3) years from the release date of this archive, the",
        "complete corresponding source code for GHostDMI and all bundled GPL/LGPL",
        "components listed below will be provided at no charge beyond reasonable",
        "distribution cost by opening a request at:",
        "  https://github.com/Sathyanarayanaa-T/GHostDMI/issues",
        "",
        "Upstream Source Repositories",
        "----------------------------",
        "- GHostDMI       : https://github.com/Sathyanarayanaa-T/GHostDMI",
        "- libdatachannel : https://github.com/paullouisageneau/libdatachannel (tag v0.25.0)",
        "- FFmpeg         : https://ffmpeg.org/releases/ (built via vcpkg ffmpeg[x264,nvcodec])",
        "- x264           : https://code.videolan.org/videolan/x264 (built via vcpkg x264)",
        "- libopus        : https://github.com/xiph/opus (built via vcpkg opus)",
        "- OpenSSL        : https://github.com/openssl/openssl (built via vcpkg openssl)",
        "- vcpkg          : https://github.com/microsoft/vcpkg",
        ""
    )

    if (-not [string]::IsNullOrWhiteSpace($VcpkgInstalledRoot)) {
        $VcpkgExe = Join-Path (Split-Path -Path $VcpkgInstalledRoot -Parent) "vcpkg.exe"
        if (Test-Path -Path $VcpkgExe -PathType Leaf) {
            $OfferLines += "vcpkg Installed Ports"
            $OfferLines += "---------------------"
            $OfferLines += (& $VcpkgExe list --triplet x64-windows 2>$null)
            $OfferLines += ""
        }
    }

    $OfferLines += "Bundled Runtime DLLs (SHA-256)"
    $OfferLines += "------------------------------"
    Get-ChildItem -Path $StageDir -Filter "*.dll" -File | Sort-Object Name | ForEach-Object {
        $DllHash = (Get-FileHash -Path $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        $OfferLines += "$DllHash  $($_.Name)"
    }
    Set-Content -Path (Join-Path $StageDir "SOURCE_OFFER.txt") -Value $OfferLines -Encoding UTF8

    # Verify required staged layout and compliance files.
    foreach ($Required in @(
        "ghostdmi.exe",
        "web\index.html",
        "LICENSE",
        "THIRD_PARTY_NOTICES.md",
        "SOURCE_OFFER.txt",
        "licenses\GPL-3.0-or-later.txt",
        "licenses\Apache-2.0.txt",
        "licenses\MPL-2.0.txt"
    )) {
        if (-not (Test-Path -Path (Join-Path $StageDir $Required) -PathType Leaf)) {
            throw "Required staged file missing: '$Required'."
        }
    }

    # Final forbidden-DLL and build-tool-DLL sweep across staged bundle.
    Get-ChildItem -Path $StageDir -Filter "*.dll" -Recurse -File | ForEach-Object {
        $Lower = $_.Name.ToLowerInvariant()
        if ($ForbiddenDllPatterns -contains $Lower) {
            throw "Forbidden proprietary GPU DLL '$($_.Name)' detected in staged bundle."
        }
        if ($Lower -match $ExcludedToolDllRegex) {
            throw "Build-tool DLL '$($_.Name)' must not be bundled in staged release."
        }
    }

    # If dumpbin.exe is available (VS Developer PowerShell), verify PE import table.
    $Dumpbin = Get-Command "dumpbin.exe" -ErrorAction SilentlyContinue
    if ($Dumpbin) {
        $Deps = (& $Dumpbin.Source /dependents (Join-Path $StageDir "ghostdmi.exe") 2>&1) | Out-String
        foreach ($Bad in $ForbiddenDllPatterns) {
            if ($Deps -imatch [regex]::Escape($Bad)) {
                throw "Forbidden hard-linked proprietary GPU DLL '$Bad' found in PE imports of ghostdmi.exe"
            }
        }
        Write-Host "[package-windows] dumpbin import audit passed: no forbidden GPU DLLs."
    } else {
        Write-Host "[package-windows] note: dumpbin.exe not found on PATH; skipping PE import audit."
    }

    if (-not $SkipRuntimeDllCheck) {
        $DllCount = (Get-ChildItem -Path $StageDir -Filter "*.dll" -File).Count
        if ($DllCount -eq 0) {
            Write-Warning "No runtime DLLs were staged. Pass -DllDir <vcpkg>\installed\x64-windows\bin unless ghostdmi.exe is statically linked."
        } else {
            Write-Host "[package-windows] Staged $DllCount runtime DLL(s)."
        }
    }

    $ZipPath = Join-Path $OutDir "$PackageName.zip"
    if (Test-Path -Path $ZipPath) {
        Remove-Item -Path $ZipPath -Force
    }
    Compress-Archive -Path $StageDir -DestinationPath $ZipPath -Force

    $Hash = (Get-FileHash -Path $ZipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $ShaPath = "$ZipPath.sha256"
    Set-Content -Path $ShaPath -Value "$Hash  $(Split-Path -Leaf $ZipPath)" -Encoding Ascii -NoNewline

    $SizeMb = [math]::Round((Get-Item $ZipPath).Length / 1MB, 2)
    Write-Host "[package-windows] Created $ZipPath ($SizeMb MB)"
    Write-Host "[package-windows] SHA-256: $Hash ($ShaPath)"
} finally {
    if (Test-Path -Path $StageRoot) {
        Remove-Item -Path $StageRoot -Recurse -Force
    }
}
