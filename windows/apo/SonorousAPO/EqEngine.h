/*
    Sonorous Equaliser - EqEngine
    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace sonorous {

struct Band {
    bool   enabled = true;
    double freqHz  = 1000.0;
    double gainDb  = 0.0;
    double q       = 1.0;
};

struct EqParams {
    bool   bypass   = false;
    double preampDb = 0.0;
    double volumeDb = 0.0;
    bool   limiter  = true;
    std::vector<Band> bands;
    bool   compEnabled   = false;
    double compThreshold = -20.0;
    double compRatio     = 4.0;
    double compAttackMs  = 5.0;
    double compReleaseMs  = 100.0;
    double compMakeup    = 0.0;
    double compKnee      = 2.0;
};

struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

struct EqProgram {
    bool   bypass   = false;
    bool   limiter  = false;
    double preampGain = 1.0;
    double volumeGain = 1.0;
    std::vector<Band> bands;
    std::vector<Biquad> coeffs;
    bool   compEnabled   = false;
    double compThresholdDb = -20.0;
    double compRatio       = 4.0;
    double compAttackCoef  = 0.0;
    double compReleaseCoef = 0.0;
    double compMakeupGain  = 1.0;
    double compKneeDb      = 2.0;
};

class EqEngine {
public:
    static const unsigned kMaxBands = 64;
    static const unsigned kMaxChannels = 32;

    EqEngine();
    ~EqEngine();

    void stop();
    void loadConfig(const wchar_t* configPath);
    void setFormat(double sampleRate, unsigned channels);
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
    double m_compEnv = 0.0;
    std::vector<double> m_z1;
    std::vector<double> m_z2;
    mutable std::mutex m_mutex;
    std::shared_ptr<const EqParams> m_params;
    std::shared_ptr<const EqProgram> m_program;
};

}
