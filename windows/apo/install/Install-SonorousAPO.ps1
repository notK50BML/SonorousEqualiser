# Install-SonorousAPO.ps1 - register the SonorousAPO DLL and attach it to render devices.
#
# Must run elevated (admin). M1 helper script - the real installer is M2 work.
#
# What it does (per Equalizer APO's documented registration mechanism):
#   1. Sets HKLM\...\CurrentVersion\Audio\DisableProtectedAudioDG=1 so audiodg
#      loads unsigned APOs (security tradeoff - see README).
#   2. Copies the DLL to a stable path and runs regsvr32 (DllRegisterServer
#      writes the CLSID + AudioEngine\AudioProcessingObjects keys).
#   3. Backs up the device's current post-mix APO GUID, then writes ours into
#      the device's FxProperties slot (,6 = post-mix / GFX since Windows 8.1).
#   4. Restarts the audio services so audiodg picks up the new chain.
#
# Usage:
#   .\Install-SonorousAPO.ps1 [-DllPath <path>] [-AllDevices] [-DeviceGuid <guid>]
# Default: installs to every active render device.
#
# Uninstall with .\Uninstall-SonorousAPO.ps1 (restores the saved child APOs).

param(
    [string]$DllPath = "",
    [switch]$AllDevices,
    [string]$DeviceGuid = "",
    [switch]$NoRestartAudio
)

$ErrorActionPreference = "Stop"

# --- elevation check ---------------------------------------------------------
$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Error "Run this script from an elevated PowerShell (admin)."
    exit 1
}

# --- locate the freshly built DLL -------------------------------------------
if ($DllPath -eq "") {
    $candidates = @(
        (Join-Path $PSScriptRoot "..\SonorousAPO\x64\Release\SonorousAPO.dll"),
        (Join-Path $PSScriptRoot "..\SonorousAPO\x64\Debug\SonorousAPO.dll")
    )
    foreach ($c in $candidates) {
        if (Test-Path $c) { $DllPath = (Resolve-Path $c).Path; break }
    }
}
if ($DllPath -eq "" -or -not (Test-Path $DllPath)) {
    Write-Error "SonorousAPO.dll not found. Build the x64 Release configuration or pass -DllPath."
    exit 1
}

# --- 1. allow unsigned APOs --------------------------------------------------
$audioKey = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Audio"
if (-not (Test-Path $audioKey)) { New-Item -Path $audioKey -Force | Out-Null }
Set-ItemProperty -Path $audioKey -Name "DisableProtectedAudioDG" -Value 1 -Type DWord
Write-Host "[1/4] DisableProtectedAudioDG=1 set (unsigned APOs will load)."

# --- 2. install the DLL and self-register ------------------------------------
$installDir = "C:\Program Files\SonorousEqualiser"
New-Item -ItemType Directory -Force -Path $installDir | Out-Null
Copy-Item $DllPath (Join-Path $installDir "SonorousAPO.dll") -Force
$installedDll = Join-Path $installDir "SonorousAPO.dll"

$proc = Start-Process -FilePath "$env:SystemRoot\System32\regsvr32.exe" `
    -ArgumentList "/s `"$installedDll`"" -Wait -PassThru
if ($proc.ExitCode -ne 0) {
    Write-Error "regsvr32 failed with exit code $($proc.ExitCode)."
    exit 1
}
Write-Host "[2/4] DLL installed to $installDir and self-registered."

# --- config default -----------------------------------------------------------
$configDir = "C:\ProgramData\SonorousEqualiser"
New-Item -ItemType Directory -Force -Path $configDir | Out-Null
$configPath = Join-Path $configDir "config.txt"
if (-not (Test-Path $configPath)) {
    Copy-Item (Join-Path $PSScriptRoot "..\config\config.example.txt") $configPath
    Write-Host "      Default config written to $configPath"
}
$appKey = "HKLM:\SOFTWARE\SonorousEqualiser"
if (-not (Test-Path $appKey)) { New-Item -Path $appKey -Force | Out-Null }
Set-ItemProperty -Path $appKey -Name "ConfigPath" -Value $configPath -Type String
Set-ItemProperty -Path $appKey -Name "InstallPath" -Value $installDir -Type String

# --- 3. attach to render devices ---------------------------------------------
$renderRoot = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render"
$postMixKey = "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},6"   # post-mix (GFX) slot, Win 8.1+
$modeKey1   = "{d3993a3f-99c2-4402-b5ec-a92a0367664b},5"   # processing-mode sets (MULTI_SZ)
$modeKey2   = "{d3993a3f-99c2-4402-b5ec-a92a0367664b},6"
$defaultMode = "{C18E2F7E-933D-4965-B7D1-1EEF228D2AF3}"    # AUDIO_SIGNALPROCESSINGMODE_DEFAULT
$ourClsid = "{35FB69D4-C353-453E-ADE3-B821BBF67BBE}"       # SonorousAPO post-mix CLSID
$backupRoot = "HKLM:\SOFTWARE\SonorousEqualiser\ChildAPOs"

$devices = Get-ChildItem $renderRoot -ErrorAction SilentlyContinue
$attached = 0
foreach ($device in $devices) {
    $guid = $device.PSChildName
    $propsPath = Join-Path $device.PSPath "Properties"
    $nameValue = (Get-ItemProperty -Path $propsPath -Name "{a45c254e-df1c-4efd-8020-67d146a850e0},2" -ErrorAction SilentlyContinue)."{a45c254e-df1c-4efd-8020-67d146a850e0},2"
    if ($nameValue) { $nameValue = [string]$nameValue } else { $nameValue = "(unknown device)" }

    if ($DeviceGuid -ne "" -and $guid -ne $DeviceGuid) { continue }
    if ($DeviceGuid -eq "" -and -not $AllDevices) { }
    # (Default = all devices; M2 adds an active-device filter and a picker UI.)

    $fxPath = Join-Path $device.PSPath "FxProperties"
    if (-not (Get-Item $fxPath -ErrorAction SilentlyContinue)) { continue }

    # Save the existing post-mix APO so Uninstall can restore it.
    # Only back up if it isn't already our own CLSID (avoid backing up ourselves on re-install).
    $existing = (Get-ItemProperty -Path $fxPath -Name $postMixKey -ErrorAction SilentlyContinue).$postMixKey
    $backupPath = Join-Path $backupRoot $guid
    if (-not (Test-Path $backupPath)) { New-Item -Path $backupPath -Force | Out-Null }

    $existingStr = if ($existing) { [string]$existing } else { "(none)" }
    if ($existingStr -ne $ourClsid) {
        Set-ItemProperty -Path $backupPath -Name "PostMix" -Value $existingStr -Type String
    }

    New-ItemProperty -Path $fxPath -Name $postMixKey -PropertyType String -Value $ourClsid -Force | Out-Null

    # Make sure the default processing mode is listed for the new-style slots.
    foreach ($mk in @($modeKey1, $modeKey2)) {
        $current = (Get-ItemProperty -Path $fxPath -Name $mk -ErrorAction SilentlyContinue).$mk
        if (-not $current) {
            New-ItemProperty -Path $fxPath -Name $mk -PropertyType MultiString -Value @($defaultMode) -Force | Out-Null
            Set-ItemProperty -Path (Join-Path $backupRoot $guid) -Name ($mk + ".saved") -Value "created" -Type String
        }
    }

    Write-Host ("[3/4] Attached: {0}  ({1})" -f $nameValue, $guid)
    $attached++
}

if ($attached -eq 0) {
    Write-Warning "No render devices matched. Nothing attached."
    exit 1
}

# --- 4. restart audio ----------------------------------------------------------
if (-not $NoRestartAudio) {
    Write-Host "[4/4] Restarting Windows Audio services..."
    Restart-Service -Name "AudioEndpointBuilder" -Force
    Restart-Service -Name "audiosrv" -Force
} else {
    Write-Host "[4/4] Skipped audio restart (-NoRestartAudio). Toggle your output device to reload the APO."
}

Write-Host ""
Write-Host "Done. Edit $configPath and hear the change. Uninstall with Uninstall-SonorousAPO.ps1."
