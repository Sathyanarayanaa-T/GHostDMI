<#
.SYNOPSIS
    Adds a Start Menu shortcut (and optional Desktop shortcut) for LLGSS so you
    can launch the Host Control UI without opening a terminal.
#>
param(
    [switch]$Desktop
)
$ErrorActionPreference = "Stop"

$ExePath = Join-Path $PSScriptRoot "llgss.exe"
if (-not (Test-Path $ExePath)) {
    throw "llgss.exe not found next to this script ($ExePath)."
}

$Shell = New-Object -ComObject WScript.Shell
$StartMenu = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs\LLGSS.lnk"
$Shortcut = $Shell.CreateShortcut($StartMenu)
$Shortcut.TargetPath = $ExePath
$Shortcut.Arguments = "--ui"
$Shortcut.WorkingDirectory = $PSScriptRoot
$Shortcut.Description = "LLGSS Low-Latency Game Streaming Service"
$Shortcut.Save()
Write-Host "Created Start Menu shortcut: $StartMenu"

if ($Desktop) {
    $DesktopPath = Join-Path ([Environment]::GetFolderPath("Desktop")) "LLGSS.lnk"
    $DShortcut = $Shell.CreateShortcut($DesktopPath)
    $DShortcut.TargetPath = $ExePath
    $DShortcut.Arguments = "--ui"
    $DShortcut.WorkingDirectory = $PSScriptRoot
    $DShortcut.Description = "LLGSS Low-Latency Game Streaming Service"
    $DShortcut.Save()
    Write-Host "Created Desktop shortcut: $DesktopPath"
}
