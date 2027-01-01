<#
.SYNOPSIS
    Package GHostDMI into a self-contained portable Windows x64 ZIP with SHA-256 checksum.

.DESCRIPTION
    Stages ghostdmi.exe, web/, README.md (and LICENSE if present), plus required
    runtime DLLs from -DllDir or vcpkg. Explicitly refuses to bundle proprietary
    NVIDIA driver DLLs (nvcuda.dll, nvEncodeAPI64.dll, nvEncodeAPI.dll, nvcuvid.dll).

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

    $LicensePath = Join-Path $RepoRoot "LICENSE"
    if (Test-Path -Path $LicensePath -PathType Leaf) {
        Copy-Item -Path $LicensePath -Destination (Join-Path $StageDir "LICENSE") -Force
    }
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
        Copy-Item -Path $_.FullName -Destination (Join-Path $StageDir $_.Name) -Force
    }

    # Copy runtime DLLs from -DllDir / vcpkg bin (skipping forbidden GPU driver DLLs and refusing them if flagged).
    if (-not [string]::IsNullOrWhiteSpace($DllDir)) {
        if (-not (Test-Path -Path $DllDir -PathType Container)) {
            throw "Specified -DllDir does not exist: '$DllDir'"
        }
        Write-Host "[package-windows] Copying runtime DLLs from $DllDir"
        Get-ChildItem -Path $DllDir -Filter "*.dll" -File | ForEach-Object {
            $Lower = $_.Name.ToLowerInvariant()
            if ($ForbiddenDllPatterns -contains $Lower) {
                throw "Refusing to bundle forbidden proprietary GPU DLL '$($_.Name)' found in '$DllDir'."
            }
            Copy-Item -Path $_.FullName -Destination (Join-Path $StageDir $_.Name) -Force
        }
    }

    # Verify required staged layout.
    if (-not (Test-Path -Path (Join-Path $StageDir "ghostdmi.exe") -PathType Leaf)) {
        throw "Staged ghostdmi.exe missing."
    }
    if (-not (Test-Path -Path (Join-Path $StageDir "web\index.html") -PathType Leaf)) {
        throw "Staged web\index.html missing."
    }

    # Final forbidden-DLL sweep across staged bundle.
    Get-ChildItem -Path $StageDir -Filter "*.dll" -Recurse -File | ForEach-Object {
        $Lower = $_.Name.ToLowerInvariant()
        if ($ForbiddenDllPatterns -contains $Lower) {
            throw "Forbidden proprietary GPU DLL '$($_.Name)' detected in staged bundle."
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
