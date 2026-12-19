# Sonorous Equaliser

A **direct volume control equaliser with system-wide control** for Windows and Android.

- **Windows** — system-wide by design: a native Audio Processing Object (APO) installed into the
  Windows audio engine, so every application's audio passes through the EQ chain. Volume is applied
  *after* the EQ (direct volume control) with a limiter for headroom.
- **Android** — system-wide without root, using the best mechanism each device supports:
  1. Global output mix (session 0) `DynamicsProcessing` — shapes every app at once where the device allows it,
  2. Per-app audio-session attach as a fallback,
  3. Optional playback-capture + custom DSP re-route (advanced mode, RootlessJamesDSP-style),
  with fine-grained digital volume (1% steps) between Android's coarse volume steps.

## Status

**M1 in progress — Windows APO proof of concept** (`windows/apo/`): APO DLL with 10-band biquad
EQ + preamp + post-EQ DVC volume + limiter, config-file driven, with PowerShell
install/uninstall scripts. Needs a Visual Studio 2022 C++ build (no WDK). See
[windows/apo/README.md](windows/apo/README.md). Licensed GPL-3.0-or-later.

Earlier research phase:

| Document | Contents |
|---|---|
| [docs/RESEARCH.md](docs/RESEARCH.md) | How system-wide audio processing actually works on each OS, what the reference projects do, what is impossible without root, licensing findings |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Proposed component map, DSP chain design, DVC strategy per platform, repo layout, milestones, risks |
| [reference/](reference/README.md) | Cloned upstream repos studied during research (read-only; see the index for why each one matters) |

## Name

Working title: **Sonorous Equaliser**. Folder/package naming convention: `SonorousEqualiser` /
`com.notk50bml.sonorous` (renameable before first release).
