# Uninstall-SonorousAPO.ps1 - detach the APO from all devices, restore the
# original child APOs that Install-SonorousAPO.ps1 backed up, and unregister.
#
# Must run elevated (admin).

$ErrorActionPreference = "Stop"

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Error "Run this script from an elevated PowerShell (admin)."
    exit 1
}

$renderRoot = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render"
$postMixKey = "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},6"
$backupRoot = "HKLM:\SOFTWARE\SonorousEqualiser\ChildAPOs"
$ourClsid = "{35FB69D4-C353-453E-ADE3-B821BBF67BBE}"

# --- restore each device's original post-mix APO ------------------------------
$devices = Get-ChildItem $renderRoot -ErrorAction SilentlyContinue
foreach ($device in $devices) {
    $guid = $device.PSChildName
    $fxPath = Join-Path $device.PSPath "FxProperties"
    $backupPath = Join-Path $backupRoot $guid
    if (-not (Get-Item $fxPath -ErrorAction SilentlyContinue)) { continue }

    $current = (Get-ItemProperty -Path $fxPath -Name $postMixKey -ErrorAction SilentlyContinue).$postMixKey
    if ($current -ne $ourClsid) { continue }   # we are not attached here

    $saved = (Get-ItemProperty -Path $backupPath -Name "PostMix" -ErrorAction SilentlyContinue).PostMix
    if ($saved -and $saved -ne "(none)") {
        Set-ItemProperty -Path $fxPath -Name $postMixKey -Value ([string]$saved) -Type String
    } else {
        Remove-ItemProperty -Path $fxPath -Name $postMixKey -ErrorAction SilentlyContinue
    }
    Remove-Item $backupPath -Recurse -Force -ErrorAction SilentlyContinue
    Write-Host "Restored original APO on $guid"
}

# --- unregister the COM server -------------------------------------------------
$installedDll = "C:\Program Files\SonorousEqualiser\SonorousAPO.dll"
if (Test-Path $installedDll) {
    Start-Process -FilePath "$env:SystemRoot\System32\regsvr32.exe" `
        -ArgumentList "/s /u `"$installedDll`"" -Wait | Out-Null
    Remove-Item (Split-Path $installedDll) -Recurse -Force -ErrorAction SilentlyContinue
}
Remove-Item "HKLM:\SOFTWARE\SonorousEqualiser" -Recurse -Force -ErrorAction SilentlyContinue

# --- restore signature enforcement ---------------------------------------------
# (Comment these two lines out if you still use other unsigned APOs.)
Remove-ItemProperty -Path "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Audio" `
    -Name "DisableProtectedAudioDG" -ErrorAction SilentlyContinue

Restart-Service -Name "AudioEndpointBuilder" -Force
Restart-Service -Name "audiosrv" -Force

Write-Host "SonorousAPO uninstalled; stock audio chain restored."
