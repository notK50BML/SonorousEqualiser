/*
    Sonorous Equaliser - EqEngine
    Direct volume control equaliser DSP engine for the Windows APO.

    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later

    Signal chain (real-time, per sample):
        preamp -> [parametric biquad bands] -> compressor -> volume (DVC) -> limiter -> output

    Config is parsed on a background thread into an immutable EqProgram snapshot;
    APOProcess swaps the snapshot under a mutex and never allocates.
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
    // One fully parametric peaking band.
    struct Band
    {
        bool   enabled = true;
        double freqHz  = 1000.0;   // centre frequency
        double gainDb  = 0.0;      // peak gain
        double q       = 1.0;      // bandwidth
    };

    // User-visible configuration (parsed from config.txt).
    struct EqParams
    {
        bool   bypass   = false;
        double preampDb = 0.0;     // applied before EQ (headroom for boosts)
        double volumeDb = 0.0;     // direct volume control: applied AFTER EQ+compressor
        bool   limiter  = true;    // soft ceiling at full scale
        std::vector<Band> bands;

        // Compressor (feed-forward, RMS envelope).
        bool   compEnabled   = false;
        double compThreshold = -20.0;   // dBFS
        double compRatio     = 4.0;     // :1
        double compAttackMs  = 5.0;
        double compReleaseMs = 100.0;
        double compMakeup    = 0.0;     // dB
        double compKnee      = 2.0;     // dB soft knee
    };

    // Normalised biquad coefficients (a0 == 1), transposed direct form II.
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };

    // Immutable real-time program. Swapped wholesale so APOProcess is lock-free
    // apart from the shared_ptr read.
    struct EqProgram
    {
        bool   bypass   = false;
        bool   limiter  = false;
        double preampGain = 1.0;
        double volumeGain = 1.0;

        std::vector<Band> bands;
        std::vector<Biquad> coeffs; // one per band, built for current sample rate

        bool   compEnabled   = false;
        double compThresholdDb = -20.0;  // dBFS
        double compRatio       = 4.0;    // :1
        double compAttackCoef  = 0.0;    // per-sample smoothing coefficient
        double compReleaseCoef = 0.0;
        double compMakeupGain  = 1.0;    // linear
        double compKneeDb      = 2.0;    // dB soft-knee width
    };

    /*
        EqEngine owns:
        - config file parsing + background watcher (non-RT)
        - biquad design + program building (non-RT)
        - real-time processing (RT, called from APOProcess, never allocates)
    */
    class EqEngine
    {
    public:
        static const unsigned kMaxBands = 64;
        static const unsigned kMaxChannels = 32;

        EqEngine();
        ~EqEngine();

        void stop();

        // Load config from file (non-RT). Called during APO Initialize.
        void loadConfig(const wchar_t* configPath);

        // Called from LockForProcess (non-RT): redesign biquads for the format.
        void setFormat(double sampleRate, unsigned channels);

        // Real-time: process interleaved float32 frames in place. Never allocates,
        // never blocks. Compressor envelope persists across calls as member state.
        void process(float* samples, unsigned frameCount, unsigned channels);

        std::shared_ptr<const EqParams> currentParams() const;

        static std::vector<Band> defaultBands();

    private:
        std::shared_ptr<const EqProgram> buildProgram(const EqParams& params, double sampleRate) const;
        void watchThread();
        static long long fileTimestamp(const std::wstring& path);
        static bool parseConfig(const std::wstring& path, EqParams& out);

        double compProcess(double x);

        std::wstring m_configPath;
        std::thread m_watcher;
        std::atomic<bool> m_stop{ false };
        double m_sampleRate = 48000.0;
        unsigned m_channels = 2;
        bool m_started = false;

        // Compressor envelope state (persists across APOProcess calls, RT-only).
        double m_compEnv = 0.0;

        std::vector<double> m_z1;
        std::vector<double> m_z2;

        mutable std::mutex m_mutex;
        std::shared_ptr<const EqParams> m_params;
        std::shared_ptr<const EqProgram> m_program;
    };
}
