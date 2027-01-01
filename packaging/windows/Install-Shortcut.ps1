<#
.SYNOPSIS
    Adds a Start Menu shortcut (and optional Desktop shortcut) for GHostDMI so you
    can launch the Host Control UI without opening a terminal.
#>
param(
    [switch]$Desktop
)
$ErrorActionPreference = "Stop"

$ExePath = Join-Path $PSScriptRoot "ghostdmi.exe"
if (-not (Test-Path $ExePath)) {
    throw "ghostdmi.exe not found next to this script ($ExePath)."
}

$IconPath = Join-Path $PSScriptRoot "ghostdmi.ico"
$Shell = New-Object -ComObject WScript.Shell
$StartMenu = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs\GHostDMI.lnk"
$Shortcut = $Shell.CreateShortcut($StartMenu)
$Shortcut.TargetPath = $ExePath
$Shortcut.Arguments = "--ui"
$Shortcut.WorkingDirectory = $PSScriptRoot
$Shortcut.Description = "GHostDMI — Possess your TV."
if (Test-Path $IconPath) { $Shortcut.IconLocation = "$IconPath,0" }
$Shortcut.Save()
Write-Host "Created Start Menu shortcut: $StartMenu"

if ($Desktop) {
    $DesktopPath = Join-Path ([Environment]::GetFolderPath("Desktop")) "GHostDMI.lnk"
    $DShortcut = $Shell.CreateShortcut($DesktopPath)
    $DShortcut.TargetPath = $ExePath
    $DShortcut.Arguments = "--ui"
    $DShortcut.WorkingDirectory = $PSScriptRoot
    $DShortcut.Description = "GHostDMI — Possess your TV."
    if (Test-Path $IconPath) { $DShortcut.IconLocation = "$IconPath,0" }
    $DShortcut.Save()
    Write-Host "Created Desktop shortcut: $DesktopPath"
}
