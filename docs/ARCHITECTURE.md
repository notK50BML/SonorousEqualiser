# Architecture proposal — Sonorous Equaliser

Status: proposal for review. No code written yet.

## Goals

- One EQ engine concept, two platform front-ends: **Windows (system-wide APO)** and
  **Android (no-root system-wide)**.
- **Direct volume control**: EQ runs at full scale; volume is applied after the DSP chain with
  headroom management, so boosts never clip and low volume never wastes EQ resolution.
- System-wide on Windows (APO in the audio engine); system-wide on Android via tiered fallback.
- UI consistent with the OuterTune family (Jetpack Compose / Compose Desktop).

## Non-goals (v1)

- Root/Magisk modules (possible later; the tier design leaves room for it).
- Convolution/IR room correction, surround virtualisation (later effects, same chain).
- Remapping Android's physical volume buttons (impossible without root).

## Component map

```
SonorousEqualiser/
├── docs/                     research + architecture (this folder)
├── reference/                cloned upstream studies (read-only, gitignored)
├── shared/                   (later) Kotlin MP DSP math: biquads, curve merge, limiter design
├── windows/
│   ├── apo/                  C++ COM APO DLL — the system-wide engine
│   ├── setup/                installer: COM registration + per-device FxProperties writes
│   └── ui/                   Compose Desktop control panel
└── android/
    └── app/                  Kotlin + Compose app, tiered session handling
```

## DSP chain (shared concept, both platforms)

```
input → preamp/input trim → EQ (biquad cascade, ≥10 bands; parametric later)
      → headroom/limiter → post-EQ volume (DVC gain) → output
```

- Config is a plain file the engine watches for changes (Equalizer APO model — no IPC needed):
  band gains/frequencies/Qs, preamp, DVC volume, limiter ceiling, bypass, per-output presets.
- Per-output-device presets on both platforms (Windows: per render device APO instance;
  Android: per audio route, as eigentone does).

## Windows details

| Piece | Decision |
|---|---|
| APO skeleton | Base on Microsoft Windows-driver-samples APO (MIT), not GPLv2 Equalizer APO code |
| Install slot | Default **SFX/MFX**; expose pre-mix vs post-mix choice (LFX/SFX vs GFX/MFX/EFX) in the installer; save/restore original APO GUIDs for clean uninstall |
| Engine | Biquad cascade + gain + look-ahead limiter in float; config file watched (ReadDirectoryChangesW or polling timestamp) |
| UI ↔ engine | UI edits the config file; "Direct volume" mode keeps endpoint volume at 100% and maps the UI slider / hotkeys to post-EQ gain in the config |
| Installer | MSI (WiX) preferred over NSIS for modern Windows packaging; must handle device arrivals (new render devices get the APO written too — re-scan on device-change notifications) |
| Signing | Unsigned APOs need test-signing on some setups; plan EV cert before public release |

## Android details

| Piece | Decision |
|---|---|
| Tiered engine | Mode 1: `DynamicsProcessing` on session 0 (global). Mode 2: per-app session attach (monitor + attach). Mode 3 (opt-in, later): Shizuku session discovery. Mode 4 (opt-in, later): playback-capture re-route with native DSP |
| Mode reporting | Settings screen shows exactly what the phone accepted (eigentone pattern) — session 0 is device-dependent |
| DSP | `DynamicsProcessing` custom engine; design the EQ as one merged curve (eigentone samples 128 bands instead of stacked biquads — avoids inter-band ripple) |
| DVC | Fine volume: pick stream step above target, trim remainder in DSP input gain (1% steps); preamp + headroom + limiter against clipping; bypass with loudness matching for A/B |
| Foreground | Foreground service + persistent notification while active (all tier-1/2 apps do this) |
| Min SDK | 11+ (eigentone floor) for usable session APIs; target latest |

## Milestones

1. **M1 — Windows APO PoC** *(in progress, `windows/apo/`)*: APO DLL (plain COM, v143, no WDK)
   with 10-band biquad EQ + preamp + post-EQ DVC volume + soft limiter; config-file watcher;
   PowerShell install/uninstall scripts implementing the documented FxProperties registration.
   Remaining: build on VS 2022, install on one device, verify audible change + live reload.
2. **M2 — Windows installer**: device picker, COM registration, FxProperties writes, uninstall restore.
3. **M3 — Windows UI**: Compose Desktop panel, presets, limiter, Direct volume mode + hotkeys.
4. **M4 — Android app core**: session-0 DynamicsProcessing EQ, bypass, per-route presets, fine volume.
5. **M5 — Android fallbacks**: per-app session mode + Shizuku discovery.
6. **M6 — Evaluation**: capture-based mode (latency/blocked-app tradeoffs) — build only if M4/M5
   coverage disappoints on real devices.

## Risks

| Risk | Mitigation |
|---|---|
| Session 0 rejected on some Android phones | Tiered fallback + clear mode reporting (M4→M5) |
| Windows APO debugging is painful (audiodg crashes kill audio) | Start from Microsoft sample; keep APO minimal; develop with audio recovery plan (safe mode / `DisableProtectedAudioDG` toggle documented) |
| Protected content / unsigned APO issues | Document `DisableProtectedAudioDG` tradeoff; sign before release |
| Capture-mode latency + blocked apps (Android M6) | Treat as opt-in advanced mode, not the default path |
| Licensing mixing (GPLv2 EAPO vs GPLv3 refs) | Clean-room our own engine; references stay read-only |
