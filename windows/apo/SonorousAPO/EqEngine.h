/*
    Sonorous Equaliser - EqEngine
    Direct volume control equaliser DSP engine for the Windows APO.

    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.
*/

#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace sonorous
{
    // One EQ band (peaking filter).
    struct Band
    {
        double freqHz = 1000.0;
        double gainDb = 0.0;
        double q = 1.0;
    };

    // What the user configures (parsed from the config file).
    struct EqParams
    {
        bool bypass = false;
        double preampDb = 0.0;   // applied before the EQ
        double volumeDb = 0.0;   // direct volume control: applied AFTER the EQ
        bool limiter = true;
        std::vector<Band> bands;
    };

    // Normalised biquad coefficients (a0 == 1), transposed direct form II.
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };

    // Everything the real-time path needs, built as one immutable snapshot.
    // APOProcess picks up a new snapshot via a shared_ptr swap - never torn state.
    struct EqProgram
    {
        bool bypass = false;
        bool limiter = false;
        double preampGain = 1.0;
        double volumeGain = 1.0;
        std::vector<Band> bands;
        std::vector<Biquad> coeffs; // one per band, for the current sample rate
    };

    /*
        EqEngine owns:
        - parsing and watching the config file (background thread, non-RT)
        - building immutable EqProgram snapshots (non-RT)
        - applying the program to interleaved float32 audio (RT, called from APOProcess)

        Signal chain:  preamp -> peaking biquad cascade -> volume (DVC) -> soft limiter

        RT rules: process() never allocates. Biquad state lives in fixed-size
        buffers preallocated in setFormat(); configs beyond kMaxBands/kMaxChannels
        are clamped.
    */
    class EqEngine
    {
    public:
        static const unsigned kMaxBands = 64;
        static const unsigned kMaxChannels = 32;

        EqEngine();
        ~EqEngine();

        // Start watching the config file (non-RT). Safe to call again with a new path.
        void start(const std::wstring& configPath);
        void stop();

        // Called from LockForProcess (non-RT): rebuilds coefficients for the format.
        void setFormat(double sampleRate, unsigned channels);

        // Real-time: process interleaved float32 frames in place. Never blocks.
        void process(float* samples, unsigned frameCount, unsigned channels);

        // For diagnostics / future UI.
        std::shared_ptr<const EqParams> currentParams() const;

        static std::vector<Band> defaultBands();

    private:
        std::shared_ptr<const EqProgram> buildProgram(const EqParams& params, double sampleRate) const;
        void watchThread();
        static long long fileTimestamp(const std::wstring& path);
        static bool parseConfig(const std::wstring& path, EqParams& out);

        std::wstring m_configPath;
        std::thread m_watcher;
        std::atomic<bool> m_stop{ false };
        double m_sampleRate = 48000.0;
        unsigned m_channels = 2;
        bool m_started = false;

        // Fixed-size RT state: z1/z2 per (band, channel), zeroed on format change.
        std::vector<double> m_z1;
        std::vector<double> m_z2;

        mutable std::mutex m_mutex;
        std::shared_ptr<const EqParams> m_params;   // latest parsed config
        std::shared_ptr<const EqProgram> m_program; // what process() consumes
    };
}
