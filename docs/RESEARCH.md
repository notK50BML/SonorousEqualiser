# Research: system-wide direct volume control EQ on Windows and Android

Date: 2026-12-18. All referenced repos are cloned under [`reference/`](../reference/README.md).

---

## 1. Windows — system-wide audio processing

### 1.1 The only clean route: an APO (Audio Processing Object)

A normal user-mode app cannot touch other apps' audio on Windows. The supported way to process
**all** system audio is to install an **APO** — a COM DLL that the Windows audio engine
(`audiodg.exe`) loads into a render device's effect chain. Every application's stream then passes
through it before the device.

Reference implementation: **Equalizer APO** (cloned, GPLv2-only).
Layout that works, and that we should mirror:

| Upstream folder | Role |
|---|---|
| `EqualizerAPO/` | The COM APO DLL itself (`ClassFactory`, `DllMain`, `EqualizerAPO.cpp`) — registered via `HKLM\SOFTWARE\Classes\CLSID\{guid}\InprocServer32` (documented in `Wiki/Developer.txt`) |
| `parser/`, `filters/` | Config parser + DSP engine (biquad filters, preamp, convolver) |
| `Setup/` | NSIS installer |
| `DeviceAPOInfo.cpp` | Per-device install logic: writes the APO's CLSID into a device's `FxProperties` registry values. Slots: **LFX/SFX = pre-mix**, **GFX/MFX/EFX = post-mix**. Device GUIDs live under `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render\{device-guid}\FxProperties` |

Installer notes learned from upstream:

- Admin rights are required (HKLM writes).
- The APO must keep the original APO GUIDs so uninstall restores the stock chain (Equalizer APO
  saves/restores `originalApoGuids`).
- Equalizer APO sets `DisableProtectedAudioDG=1` under `...\CurrentVersion\Audio` so the engine
  loads unsigned/third-party APOs even for protected content — a security tradeoff to surface in
  our installer.
- Bluetooth devices on Windows 11 may not honour the EFX slot (`DeviceAPOInfo.cpp` falls back to
  SFX/MFX there).
- The APO reads its configuration from a file (Equalizer APO uses `config\config.txt`); the UI
  simply edits that file. No IPC needed — robust and how the ecosystem already works.

Licensing alternative: Microsoft's **APO samples** in `microsoft/Windows-driver-samples`
(MIT license) are a cleaner skeleton base than adapting GPLv2 Equalizer APO code.

### 1.2 Direct volume control on Windows

- **Volume after EQ**: apply user volume as a post-EQ gain stage inside the APO (plus a limiter so
  EQ boosts can't clip). The EQ then always runs at full resolution regardless of loudness — the
  core DVC property.
- The system volume keys cannot be globally intercepted by a normal app. Options, in order of
  sanity: (a) our control UI has the primary volume control and writes APO gain; (b) global
  hotkeys (e.g. RegisterHotKey) in the UI app; (c) leave hardware keys on the system mixer.
- Recommended: keep Windows' endpoint volume at 100% when "Direct volume" mode is on, and let the
  APO own loudness. Provide a bypass toggle for instant A/B.

---

## 2. Android — system-wide audio processing without root

Verified against four cloned repos plus eigentone's `docs/KNOWN-LIMITS.md`.

### 2.1 The four tiers (best → most invasive)

| # | Mechanism | Used by | Coverage | Notes |
|---|---|---|---|---|
| 1 | `DynamicsProcessing` on **session 0 (global output mix)** | eigentone, Lucksom "Legacy mode", Equalizer314 | One instance shapes **all apps** — but deprecated by Android and **varies by phone**; eigentone falls back to per-app mode when rejected | No permissions needed. Lucksom adds headroom management + anti-buzz limiter for bass boosts |
| 2 | **Per-app session attach**: monitor announced audio sessions, attach effects to each | Wavelet (original approach) | Reliable where session 0 fails; misses apps that don't announce sessions; Android 13 changed detection (see Wavelet issue #312: non-`AudioTrack` apps not detected) | No permissions needed |
| 3 | **Shizuku/ADB-privileged session discovery**, attach public effects to real sessions incl. non-announcing ones | Lucksom "ADB/Shizuku mode" | Best no-root coverage without capture | Requires user to run/set up Shizuku; still public effects only |
| 4 | **Playback capture + custom DSP re-route**: MediaProjection consent → `AudioPlaybackCaptureConfiguration` → `AudioRecord` → own C++ DSP → `AudioTrack` | RootlessJamesDSP | Anything that doesn't block capture; **added latency**; conflicts with other `DynamicsProcessing` apps (Wavelet) | Apps that block capture (Spotify, Chrome) stay unprocessed — or get muted unless excluded ("default Android behavior"); fixable only by patching those APKs (ReVanced "remove screen capture restriction"). RootlessJamesDSP filters `USAGE_MEDIA/GAME/UNKNOWN`, excludes restricted UIDs, blocked apps and its own UID |

### 2.2 What Android forbids without root (hard limits, from eigentone KNOWN-LIMITS)

- Volume buttons cannot be remapped, and apps cannot change the steps they use.
- No app-level mono/crossfeed (effects process channels independently).
- The full `Spatializer` successor needs a system permission.
- Session 0 is deprecated and phone-dependent → a robust app needs tier-2 fallback and must show
  the user what the phone accepted.

### 2.3 Direct volume control on Android (no-root translation)

Poweramp's DVC (closed source; per their forum: "Poweramp bypasses a lot of the
Android/manufacturer added audio processing code… applies volume by itself") works because
Poweramp owns its whole playback pipeline and applies volume to its own stream after its DSP.
A third-party system-wide EQ cannot do that for *other* apps' streams without capture+mute or
root. What we **can** do, per tier:

- Tiers 1–3: **fine digital volume** — set Android's step just above the target and trim the
  remainder in the DSP input gain (eigentone's "volume in 1% steps"), plus preamp → EQ →
  headroom/limiter so boosts never clip (Lucksom's approach).
- Tier 4: true post-DSP volume on the re-routed stream (closest to real DVC), at the cost of
  latency and blocked-app caveats.

### 2.4 Poweramp references

- KB: "Using Direct Volume Control (DVC)" — https://forum.powerampapp.com/kb/en_us/guides/using-direct-volume-control-dvc-r42/
- "Could somebody explain to me what DVC is?" — https://forum.powerampapp.com/topic/20608-could-somebody-explain-to-me-what-dvc-is/
- "Direct Volume Control" — https://forum.powerampapp.com/topic/16217-direct-volume-control/
(The KB is Cloudflare-protected; semantics were confirmed from search excerpts + the above repos.)

---

## 3. Licensing findings

| Reference | License | Consequence |
|---|---|---|
| Equalizer APO | **GPL-2.0-only** | Adapting its code forces GPLv2-or-later components; cannot be combined with GPLv3-only code in one binary. Treat as reference/architecture study, or keep as a separate component |
| RootlessJamesDSP | GPL-3.0 | Adaptation ⇒ our code becomes GPLv3 |
| eigentone | GPL-3.0 | Same |
| Lucksom Audio_EQ | GPL-3.0 | Same |
| Microsoft APO samples | MIT | Free to base our APO skeleton on; keeps our license our choice |

**Recommendation:** write our own DSP/APO from scratch (MIT Microsoft samples as the Windows
skeleton base) and license Sonorous Equaliser **GPL-3.0** to match the OuterTune forks. Keep
`reference/` clones read-only and outside our build.
