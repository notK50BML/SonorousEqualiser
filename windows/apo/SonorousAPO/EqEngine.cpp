/*
    Sonorous Equaliser - EqEngine
    Direct volume control equaliser DSP engine for the Windows APO.

    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later

    Signal chain (real-time, per sample):
        preamp -> [parametric biquad bands] -> feed-forward compressor -> volume (DVC) -> limiter -> output

    Config is parsed on a background thread into an immutable EqProgram snapshot;
    APOProcess swaps the snapshot under a mutex and never allocates.
*/

#include "EqEngine.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <fstream>
#include <sstream>

namespace sonorous
{
    namespace
    {
        const long long kPollIntervalMs = 250;

        double dbToGain(double db)
        {
            return std::pow(10.0, db / 20.0);
        }

        double gainToDb(double g)
        {
            return 20.0 * std::log10(std::max(g, 1e-9));
        }

        // RBJ "Audio EQ Cookbook" peaking filter.
        Biquad designPeaking(double freqHz, double gainDb, double q, double sampleRate)
        {
            Biquad c;
            double f0 = freqHz;
            if (f0 < 10.0)
                f0 = 10.0;
            if (f0 > sampleRate * 0.49)
                f0 = sampleRate * 0.49;

            const double A = std::pow(10.0, gainDb / 40.0);
            const double w0 = 2.0 * 3.14159265358979323846 * f0 / sampleRate;
            double alpha = std::sin(w0) / (2.0 * q);
            if (alpha < 0.0)
                alpha = 0.0;

            const double cosw0 = std::cos(w0);
            const double a0 = 1.0 + alpha / A;

            c.b0 = (1.0 + alpha * A) / a0;
            c.b1 = (-2.0 * cosw0) / a0;
            c.b2 = (1.0 - alpha * A) / a0;
            c.a1 = (-2.0 * cosw0) / a0;
            c.a2 = (1.0 - alpha / A) / a0;
            return c;
        }

        std::string narrow(const std::wstring& wide)
        {
            if (wide.empty())
                return std::string();
            int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), NULL, 0, NULL, NULL);
            std::string out((size_t)size, 0);
            WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), &out[0], size, NULL, NULL);
            return out;
        }

        std::wstring toLower(std::wstring s)
        {
            std::transform(s.begin(), s.end(), s.begin(), ::towlower);
            return s;
        }

        std::wstring trim(const std::wstring& s)
        {
            const wchar_t* sep = L" \t\r\n,;";
            size_t begin = s.find_first_not_of(sep);
            if (begin == std::wstring::npos)
                return std::wstring();
            size_t end = s.find_last_not_of(sep);
            return s.substr(begin, end - begin + 1);
        }

        bool parseDouble(const std::wstring& token, double& out)
        {
            if (token.empty())
                return false;
            wchar_t* end = nullptr;
            double value = wcstod(token.c_str(), &end);
            if (end == token.c_str())
                return false;
            out = value;
            return true;
        }
    }

    std::vector<Band> EqEngine::defaultBands()
    {
        static const double freqs[] = { 31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
        std::vector<Band> bands;
        bands.reserve(10);
        for (double f : freqs)
        {
            Band band;
            band.freqHz = f;
            band.gainDb = 0.0;
            band.q = 1.0;
            bands.push_back(band);
        }
        return bands;
    }

    EqEngine::EqEngine()
    {
        std::shared_ptr<EqParams> params = std::make_shared<EqParams>();
        params->bands = defaultBands();
        m_params = params;
        m_program = buildProgram(*params, m_sampleRate);
    }

    EqEngine::~EqEngine()
    {
        stop();
    }

    void EqEngine::start(const std::wstring& configPath)
    {
        stop();
        m_configPath = configPath;
        m_stop = false;

        EqParams parsed;
        if (parseConfig(configPath, parsed))
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_params = std::make_shared<const EqParams>(parsed);
            m_program = buildProgram(parsed, m_sampleRate);
        }

        m_watcher = std::thread(&EqEngine::watchThread, this);
        m_started = true;
    }

    void EqEngine::stop()
    {
        if (m_started)
        {
            m_stop = true;
            if (m_watcher.joinable())
                m_watcher.join();
            m_started = false;
        }
    }

    void EqEngine::setFormat(double sampleRate, unsigned channels)
    {
        m_sampleRate = sampleRate > 0 ? sampleRate : 48000.0;
        m_channels = channels > 0 ? channels : 2;

        const size_t stateSize = (size_t)kMaxBands * kMaxChannels;
        if (m_z1.size() != stateSize)
        {
            m_z1.assign(stateSize, 0.0);
            m_z2.assign(stateSize, 0.0);
        }
        else
        {
            std::fill(m_z1.begin(), m_z1.end(), 0.0);
            std::fill(m_z2.begin(), m_z2.end(), 0.0);
        }
        m_compEnv = 0.0;

        std::lock_guard<std::mutex> lock(m_mutex);
        m_program = buildProgram(*m_params, m_sampleRate);
    }

    std::shared_ptr<const EqProgram> EqEngine::buildProgram(const EqParams& params, double sampleRate) const
    {
        std::shared_ptr<EqProgram> program = std::make_shared<EqProgram>();
        program->bypass = params.bypass;
        program->limiter = params.limiter;
        program->preampGain = dbToGain(params.preampDb);
        program->volumeGain = dbToGain(params.volumeDb);
        program->bands = params.bands;

        program->coeffs.reserve(params.bands.size());
        for (const Band& band : params.bands)
            program->coeffs.push_back(designPeaking(band.freqHz, band.gainDb, band.q, sampleRate));

        program->compEnabled = params.compEnabled;
        program->compThresholdDb = params.compThreshold;
        program->compRatio = params.compRatio;
        program->compMakeupGain = dbToGain(params.compMakeup);
        program->compKneeDb = std::max(params.compKnee, 0.1);

        double attackSec = params.compAttackMs / 1000.0;
        double releaseSec = params.compReleaseMs / 1000.0;
        program->compAttackCoef = attackSec > 0.0 ? std::exp(-1.0 / (sampleRate * attackSec)) : 0.0;
        program->compReleaseCoef = releaseSec > 0.0 ? std::exp(-1.0 / (sampleRate * releaseSec)) : 0.0;

        return program;
    }

    void EqEngine::watchThread()
    {
        long long lastWrite = fileTimestamp(m_configPath);
        while (!m_stop)
        {
            Sleep((DWORD)kPollIntervalMs);
            if (m_stop)
                break;

            long long now = fileTimestamp(m_configPath);
            if (now != lastWrite)
            {
                lastWrite = now;
                EqParams parsed;
                if (parseConfig(m_configPath, parsed))
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_params = std::make_shared<const EqParams>(parsed);
                    m_program = buildProgram(parsed, m_sampleRate);
                }
            }
        }
    }

    long long EqEngine::fileTimestamp(const std::wstring& path)
    {
        WIN32_FILE_ATTRIBUTE_DATA data;
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
            return 0;
        return ((long long)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
    }

    bool EqEngine::parseConfig(const std::wstring& path, EqParams& out)
    {
        std::ifstream file(narrow(path));
        if (!file)
            return false;

        EqParams params;
        params.bands = defaultBands();
        bool sawBand = false;
        std::string line;
        while (std::getline(file, line))
        {
            if (!line.empty() && (unsigned char)line[0] == 0xEF)
                line.erase(0, 3);

            size_t comment = line.find_first_of("#;");
            if (comment != std::string::npos)
                line = line.substr(0, comment);

            std::wstring wide(line.size(), L' ');
            size_t wideLen = MultiByteToWideChar(CP_UTF8, 0, line.c_str(), (int)line.size(), &wide[0], (int)wide.size());
            wide.resize(wideLen > 0 ? wideLen : 0);
            std::wstring text = trim(wide);
            if (text.empty())
                continue;

            size_t colon = text.find(L':');
            std::wstring key = trim(colon == std::wstring::npos ? text : text.substr(0, colon));
            std::wstring value = colon == std::wstring::npos ? L"" : trim(text.substr(colon + 1));
            key = toLower(key);

            if (key == L"bypass")
                params.bypass = (toLower(value) == L"true" || toLower(value) == L"on" || toLower(value) == L"1");
            else if (key == L"preamp")
                parseDouble(value, params.preampDb);
            else if (key == L"volume")
                parseDouble(value, params.volumeDb);
            else if (key == L"limiter")
                params.limiter = !(toLower(value) == L"false" || toLower(value) == L"off" || toLower(value) == L"0");

            else if (key == L"compressor")
                params.compEnabled = (toLower(value) == L"true" || toLower(value) == L"on" || toLower(value) == L"1");
            else if (key == L"threshold")
                parseDouble(value, params.compThreshold);
            else if (key == L"ratio")
            {
                double r = 0;
                if (parseDouble(value, r) && r > 0.1)
                    params.compRatio = r;
            }
            else if (key == L"attack")
                parseDouble(value, params.compAttackMs);
            else if (key == L"release")
                parseDouble(value, params.compReleaseMs);
            else if (key == L"makeup")
                parseDouble(value, params.compMakeup);
            else if (key == L"knee")
                parseDouble(value, params.compKnee);

            else if (key == L"band")
            {
                std::vector<std::wstring> tokens;
                std::wstringstream stream(value);
                std::wstring token;
                while (std::getline(stream, token, L','))
                {
                    std::wstring piece = trim(token);
                    if (!piece.empty())
                        tokens.push_back(piece);
                }

                Band band = params.bands.empty() ? Band() : params.bands.front();
                bool parseOk = false;
                for (const std::wstring& piece : tokens)
                {
                    std::wstring lower = toLower(piece);
                    if (lower.size() > 1 && lower[0] == L'q')
                    {
                        double q = 0;
                        if (parseDouble(lower.substr(1), q) && q > 0.05)
                        {
                            band.q = q;
                            parseOk = true;
                        }
                    }
                    else
                    {
                        double number = 0;
                        if (!parseDouble(lower, number))
                            continue;
                        if (lower.find(L"khz") != std::wstring::npos)
                            band.freqHz = number * 1000.0;
                        else if (lower.find(L"hz") != std::wstring::npos)
                            band.freqHz = number;
                        else
                            band.gainDb = number;
                        parseOk = true;
                    }
                    if (lower == L"on" || lower == L"true" || lower == L"1")
                        band.enabled = true;
                    else if (lower == L"off" || lower == L"false" || lower == L"0")
                        band.enabled = false;
                }

                if (!sawBand && parseOk)
                {
                    params.bands.clear();
                    sawBand = true;
                }
                if (parseOk || !sawBand)
                    params.bands.push_back(band);
            }
        }

        if (params.bands.empty())
            params.bands = defaultBands();
        out = params;
        return true;
    }

    std::shared_ptr<const EqParams> EqEngine::currentParams() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_params;
    }

    double EqEngine::compProcess(double x)
    {
        const EqProgram* p = m_program.get();
        if (!p || !p->compEnabled)
            return x;

        // Peak envelope with attack/release smoothing.
        double absX = std::abs(x);
        double coef = (absX > m_compEnv) ? p->compAttackCoef : p->compReleaseCoef;
        m_compEnv = coef * m_compEnv + (1.0 - coef) * absX;
        if (m_compEnv < 1e-9)
            m_compEnv = 0.0;

        double envDb = gainToDb(m_compEnv);
        double thrDb = p->compThresholdDb;
        double halfKnee = p->compKneeDb * 0.5;

        double grDb = 0.0;
        if (envDb > thrDb + halfKnee)
        {
            // Above the knee: ratio applies.
            grDb = (envDb - thrDb) * (1.0 / p->compRatio - 1.0);
        }
        else if (envDb > thrDb - halfKnee)
        {
            // Soft-knee transition zone.
            double t = (envDb - (thrDb - halfKnee)) / p->compKneeDb;
            if (t > 0.0 && t < 1.0)
                grDb = (envDb - thrDb) * (1.0 / p->compRatio - 1.0) * (t * t);
        }

        double grLin = dbToGain(grDb) * p->compMakeupGain;
        return x * grLin;
    }

    void EqEngine::process(float* samples, unsigned frameCount, unsigned channels)
    {
        if (samples == nullptr || frameCount == 0 || channels == 0 || channels > kMaxChannels)
            return;

        std::shared_ptr<const EqProgram> program;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            program = m_program;
        }
        if (!program || program->bypass)
            return;

        const unsigned bands = program->coeffs.size();
        if (bands == 0 || bands > kMaxBands)
            return;
        if (m_z1.size() != (size_t)kMaxBands * kMaxChannels)
            return;

        double* z1 = m_z1.data();
        double* z2 = m_z2.data();

        const double preampGain = program->preampGain;
        const double volumeGain = program->volumeGain;
        const Biquad* coeffs = program->coeffs.data();

        unsigned total = frameCount * channels;
        for (unsigned i = 0; i < total; i++)
        {
            const unsigned channel = i % channels;
            double x = (double)samples[i] * preampGain;

            for (unsigned b = 0; b < bands; b++)
            {
                if (!program->bands[b].enabled)
                    continue;
                const Biquad& c = coeffs[b];
                const size_t state = (size_t)b * kMaxChannels + channel;
                double y = c.b0 * x + z1[state];
                z1[state] = c.b1 * x - c.a1 * y + z2[state];
                z2[state] = c.b2 * x - c.a2 * y;
                x = y;
            }

            x = compProcess(x);
            x *= volumeGain;

            if (program->limiter)
            {
                const double knee = 0.95;
                const double soften = 0.04;
                if (x > knee)
                    x = knee + soften * std::tanh((x - knee) / soften);
                else if (x < -knee)
                    x = -knee - soften * std::tanh((-x - knee) / soften);
                if (x > 1.0)
                    x = 1.0;
                if (x < -1.0)
                    x = -1.0;
            }

            samples[i] = (float)x;
        }
    }
}
