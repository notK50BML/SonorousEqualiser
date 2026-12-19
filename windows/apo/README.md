# SonorousAPO — Windows system-wide APO (M1 proof of concept)

A Windows **Audio Processing Object (APO)** — a COM DLL that `audiodg.exe` (the Windows audio
engine) loads into a render device's effect chain. Every application's audio passes through it,
which is what makes the EQ system-wide. Volume is applied **after** the EQ (direct volume
control) with a soft limiter, so boosts never clip and the EQ always runs at full resolution.

M1 scope: 10-band peaking EQ + preamp + post-EQ volume + limiter, config-file driven, installed
with helper scripts. **Not** in M1: UI, child-APO wrapping (stock device enhancements are
bypassed while installed), per-device configs, signing.

## Layout

```
SonorousAPO.sln
SonorousAPO/            the APO DLL (plain COM, C++17, no ATL, no WDK)
  SonorousAPO.h/.cpp    the APO class (IAudioProcessingObject / RT / Configuration)
  ClassFactory.h/.cpp   IClassFactory
  DllMain.cpp           COM server plumbing + RegisterAPO()/UnregisterAPO()
  EqEngine.h/.cpp       config parser + watcher thread + biquad cascade (GPL-3.0, ours)
config/config.example.txt
install/Install-SonorousAPO.ps1 / Uninstall-SonorousAPO.ps1
```

## Prerequisites

- **Visual Studio 2022** with the **"Desktop development with C++"** workload
  (this installs the Windows SDK — no WDK required; the APO libs
  `AudioBaseProcessingObject.lib`, `audiomediatypecrt.lib`, `audioeng.lib` ship with the SDK,
  same build model Equalizer APO uses with toolset v143).
- Admin rights to install.

## Build

1. Open `SonorousAPO.sln` in Visual Studio 2022.
2. Select **Release | x64** (audiodg.exe is 64-bit on x64 Windows; use ARM64 on ARM devices).
3. Build (Ctrl+Shift+B). Output: `SonorousAPO\x64\Release\SonorousAPO.dll`.

## Install

From an **elevated** PowerShell, in `install\`:

```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\Install-SonorousAPO.ps1
```

The script:
1. Sets `HKLM\...\CurrentVersion\Audio\DisableProtectedAudioDG = 1` — without it the audio engine
   refuses unsigned APOs. ⚠️ **Security tradeoff**: apps that need a secure audio path may behave
   differently while this is set. Removed on uninstall.
2. Copies the DLL to `C:\Program Files\SonorousEqualiser\` and runs `regsvr32` (self-registers the
   COM CLSIDs and the `AudioEngine\AudioProcessingObjects` entries).
3. Writes the default config to `C:\ProgramData\SonorousEqualiser\config.txt`.
4. For every render device: backs up the current post-mix APO GUID
   (`HKLM\SOFTWARE\SonorousEqualiser\ChildAPOs\<device>`) and writes ours into the device's
   `FxProperties` post-mix slot (`{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},6`, the Windows 8.1+ GFX
   slot), then restarts the audio services.

## Test

1. Play any audio.
2. Edit `C:\ProgramData\SonorousEqualiser\config.txt` — e.g. `band: 60hz +6.0` — and save.
   The change is live within a second (the APO polls the file; no restarts needed).
3. Try `bypass: true` for an instant A/B, and `volume: -6.0` to hear the post-EQ DVC gain.
4. Uninstall:

```powershell
.\Uninstall-SonorousAPO.ps1
```

## Troubleshooting

| Symptom | Fix |
|---|---|
| No effect at all | Confirm the script attached your active output device (it prints each one); toggle output device or restart audio services to force audiodg reload |
| Audio gone / crackling after install | Run `Uninstall-SonorousAPO.ps1` (restores stock chain); if services are wedged, reboot — the stock chain comes back |
| "APO not loaded" on a device | Some drivers only honour the old-style `{d04e05a6-...},1/2` slots; M2 installer will cover that case |
| Apps with protected content behave oddly | Expected consequence of `DisableProtectedAudioDG=1`; see above |
| Build error: missing `AudioBaseProcessingObject.lib` | Windows SDK component missing — reinstall the "Desktop development with C++" workload |

## Registration mechanics (for reviewers)

Exactly the mechanism Equalizer APO documents in its `Wiki/Developer.txt`:

1. `DisableProtectedAudioDG=1` — allow unsigned APOs.
2. `HKLM\SOFTWARE\Classes\CLSID\{clsid}\InprocServer32` (ThreadingModel `Both`) — via regsvr32.
3. `HKLM\SOFTWARE\Classes\AudioEngine\AudioProcessingObjects\{clsid}` — via the SDK's
   `RegisterAPO()` called from `DllRegisterServer`.
4. Per-device `...\MMDevices\Audio\Render\<endpoint>\FxProperties` slot `,6` (post-mix) — via the
   install script, with the original saved for restore.

Both CLSIDs (`SonorousPostMix` `{35FB69D4-C353-453E-ADE3-B821BBF67BBE}`,
`SonorousPreMix` `{F83BF4D7-707A-479F-B3D5-0DDFC7D3EDFE}`) are served by one class; the
`APOInitSystemEffects` struct passed at init time says which slot we were loaded into.
