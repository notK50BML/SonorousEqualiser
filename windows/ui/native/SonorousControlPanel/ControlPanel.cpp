/*
    Sonorous Equaliser - Windows Control Panel
    Native Win32 C++ control panel for the SonorousAPO system-wide APO.

    Writes config.txt (C:\ProgramData\SonorousEqualiser\config.txt by default).
    The APO watches that file and applies changes live - no IPC, no restart.

    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <tchar.h>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <shlobj.h>
#include <fstream>

#include "resource.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")

const TCHAR DEFAULT_CONFIG_PATH[] = _T("C:\\ProgramData\\SonorousEqualiser\\config.txt");

struct BandState {
    bool enabled = true;
    double freqHz = 1000.0;
    double gainDb = 0.0;
    double q = 1.0;
};

struct AppConfig {
    bool bypass = false;
    bool limiter = true;
    double preampDb = 0.0;
    double volumeDb = 0.0;
    BandState bands[10];
};

static AppConfig g_config;
static HWND g_hDlg = NULL;
static HWND g_hSliderPreamp = NULL;
static HWND g_hEditPreamp = NULL;
static HWND g_hSliderVolume = NULL;
static HWND g_hEditVolume = NULL;

// Slider range helpers
const int SLIDER_MIN = 0;
const int SLIDER_MAX = 1000;

static double sliderToLinear(int pos) { return (double)pos / 1000.0; }
static int linearToSlider(double v) { return (int)(v * 1000.0 + 0.5); }

static double clamp(double v, double lo, double hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

// Map a dB value in [minDb, maxDb] to slider [0, 1000]
static int dbToSliderPos(double db, double minDb, double maxDb) {
    double t = (db - minDb) / (maxDb - minDb);
    t = clamp(t, 0.0, 1.0);
    return linearToSlider(t);
}

// Map slider [0, 1000] to dB in [minDb, maxDb]
static double sliderPosToDb(int pos, double minDb, double maxDb) {
    double t = sliderToLinear(pos);
    return minDb + t * (maxDb - minDb);
}

static std::wstring dbToStr(double db) {
    TCHAR buf[32];
    if (db >= 0)
        _stprintf_s(buf, _T("+%.1f dB"), db);
    else
        _stprintf_s(buf, _T("%.1f dB"), db);
    return std::wstring(buf);
}

static std::wstring freqToStr(double hz) {
    TCHAR buf[32];
    if (hz >= 1000.0)
        _stprintf_s(buf, _T("%.1f kHz"), hz / 1000.0);
    else
        _stprintf_s(buf, _T("%.0f Hz"), hz);
    return std::wstring(buf);
}

// ----- config file I/O (same format APO parses) -----

static std::wstring configPath() {
    return DEFAULT_CONFIG_PATH;
}

static void writeConfig() {
    std::wstring path = configPath();
    // Ensure directory exists
    TCHAR dir[MAX_PATH];
    _tcsncpy_s(dir, path.c_str(), MAX_PATH);
    TCHAR* lastSlash = _tcsrchr(dir, _T('\\'));
    if (lastSlash) *lastSlash = _T('\0');
    CreateDirectory(dir, NULL);

    std::wofstream file(path);
    if (!file) return;

    file << L"# Sonorous Equaliser - APO configuration\n";
    file << L"bypass: " << (g_config.bypass ? L"true" : L"false") << L"\n";
    file << L"preamp: " << g_config.preampDb << L"\n";
    file << L"volume: " << g_config.volumeDb << L"\n";
    file << L"limiter: " << (g_config.limiter ? L"true" : L"false") << L"\n";
    file << L"\n";
    file << L"# Compressor (placeholder - wire up when compressor tab added)\n";
    file << L"compressor: false\n";
    file << L"threshold: -20\n";
    file << L"ratio: 4\n";
    file << L"attack: 5ms\n";
    file << L"release: 100ms\n";
    file << L"makeup: 0\n";
    file << L"knee: 2\n";
    file << L"\n";
    file << L"# EQ bands\n";

    static const double defaultFreqs[10] = { 31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
    for (int i = 0; i < 10; i++) {
        BandState& b = g_config.bands[i];
        file << L"band: " << defaultFreqs[i] << L"khz ";
        if (b.gainDb >= 0) file << L"+";
        file << b.gainDb << L"db q" << b.q << L" " << (b.enabled ? L"on" : L"off") << L"\n";
    }
    file.close();
}

// ----- control ID mapping for dynamic band controls -----

static const int IDC_BAND_CHECK[10] = {
    1200, 1201, 1202, 1203, 1204, 1205, 1206, 1207, 1208, 1209
};
static const int IDC_BAND_FREQ[10] = {
    1300, 1301, 1302, 1303, 1304, 1305, 1306, 1307, 1308, 1309
};
static const int IDC_BAND_GAIN[10] = {
    1400, 1401, 1402, 1403, 1404, 1405, 1406, 1407, 1408, 1409
};
static const int IDC_BAND_Q[10] = {
    1500, 1501, 1502, 1503, 1504, 1505, 1506, 1507, 1508, 1509
};
static const int IDC_BAND_LABEL[10] = {
    1600, 1601, 1602, 1603, 1604, 1605, 1606, 1607, 1608, 1609
};

static void updateBandLabel(int bandIdx) {
    TCHAR buf[64];
    _stprintf_s(buf, _T("%s"), freqToStr(g_config.bands[bandIdx].freqHz).c_str());
    SetDlgItemText(g_hDlg, IDC_BAND_LABEL[bandIdx], buf);
}

static void updateSliderAndEdit(HWND hSlider, HWND hEdit, double db, double minDb, double maxDb) {
    SendMessage(hSlider, TBM_SETPOS, TRUE, dbToSliderPos(db, minDb, maxDb));
    TCHAR buf[32];
    _stprintf_s(buf, _T("%.1f"), db);
    SetWindowText(hEdit, buf);
}

static void applyToConfig() {
    // Read preamp/volume
    TCHAR buf[32];
    GetWindowText(g_hEditPreamp, buf, 32);
    g_config.preampDb = _tstof(buf);
    GetWindowText(g_hEditVolume, buf, 32);
    g_config.volumeDb = _tstof(buf);

    g_config.bypass = (Button_GetCheck(GetDlgItem(g_hDlg, IDC_CHECK_BYPASS)) == BST_CHECKED);
    g_config.limiter = (Button_GetCheck(GetDlgItem(g_hDlg, IDC_CHECK_LIMITER)) == BST_CHECKED);

    static const double defaultFreqs[10] = { 31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
    for (int i = 0; i < 10; i++) {
        g_config.bands[i].enabled = (Button_GetCheck(GetDlgItem(g_hDlg, IDC_BAND_CHECK[i])) == BST_CHECKED);
        // freq comes from label (static default for now), gain from slider
        g_config.bands[i].freqHz = defaultFreqs[i];
        // gain slider position
        int pos = (int)SendMessage(GetDlgItem(g_hDlg, IDC_BAND_GAIN[i]), TBM_GETPOS, 0, 0);
        g_config.bands[i].gainDb = sliderPosToDb(pos, -24.0, 24.0);
        // Q slider
        int qPos = (int)SendMessage(GetDlgItem(g_hDlg, IDC_BAND_Q[i]), TBM_GETPOS, 0, 0);
        g_config.bands[i].q = sliderPosToDb(qPos, 0.2, 10.0);
    }

    writeConfig();
}

static void populateFromConfig() {
    Button_SetCheck(GetDlgItem(g_hDlg, IDC_CHECK_BYPASS), g_config.bypass ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(GetDlgItem(g_hDlg, IDC_CHECK_LIMITER), g_config.limiter ? BST_CHECKED : BST_UNCHECKED);

    updateSliderAndEdit(g_hSliderPreamp, g_hEditPreamp, g_config.preampDb, -24.0, 24.0);
    updateSliderAndEdit(g_hSliderVolume, g_hEditVolume, g_config.volumeDb, -60.0, 24.0);

    static const double defaultFreqs[10] = { 31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
    for (int i = 0; i < 10; i++) {
        BandState& b = g_config.bands[i];
        Button_SetCheck(GetDlgItem(g_hDlg, IDC_BAND_CHECK[i]), b.enabled ? BST_CHECKED : BST_UNCHECKED);
        updateBandLabel(i);

        HWND hGain = GetDlgItem(g_hDlg, IDC_BAND_GAIN[i]);
        SendMessage(hGain, TBM_SETPOS, TRUE, dbToSliderPos(b.gainDb, -24.0, 24.0));

        HWND hQ = GetDlgItem(g_hDlg, IDC_BAND_Q[i]);
        SendMessage(hQ, TBM_SETPOS, TRUE, dbToSliderPos(b.q, 0.2, 10.0));
    }
}

// ----- dialog proc -----

INT_PTR CALLBACK DialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_INITDIALOG:
        g_hDlg = hDlg;

        InitCommonControls();

        // Sliders
        g_hSliderPreamp = GetDlgItem(hDlg, IDC_SLIDER_PREAMP);
        SendMessage(g_hSliderPreamp, TBM_SETRANGE, TRUE, MAKELONG(0, 1000));
        SendMessage(g_hSliderPreamp, TBM_SETTICFREQ, 100, 0);

        g_hSliderVolume = GetDlgItem(hDlg, IDC_SLIDER_VOLUME);
        SendMessage(g_hSliderVolume, TBM_SETRANGE, TRUE, MAKELONG(0, 1000));
        SendMessage(g_hSliderVolume, TBM_SETTICFREQ, 100, 0);

        g_hEditPreamp = GetDlgItem(hDlg, IDC_EDIT_PREAMP);
        g_hEditVolume = GetDlgItem(hDlg, IDC_EDIT_VOLUME);

        static const double defaultFreqs[10] = { 31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
        for (int i = 0; i < 10; i++) {
            // Checkbox
            HWND hCheck = CreateWindow(
                _T("BUTTON"), _T(""), WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                185, 212 + i * 22, 20, 14, hDlg, (HMENU)IDC_BAND_CHECK[i], NULL, NULL);
            SendMessage(hCheck, BM_SETCHECK, BST_CHECKED, 0);

            // Freq label
            HWND hFreq = CreateWindow(
                _T("STATIC"), freqToStr(defaultFreqs[i]).c_str(),
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                60, 212 + i * 22, 40, 14, hDlg, (HMENU)IDC_BAND_LABEL[i], NULL, NULL);

            // Gain slider
            HWND hGain = CreateWindow(
                _T("msctls_trackbar32"), _T(""),
                WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS | TBS_HORZ | TBS_TRANSPARENTBKGND,
                110, 210 + i * 22, 70, 24, hDlg, (HMENU)IDC_BAND_GAIN[i], NULL, NULL);
            SendMessage(hGain, TBM_SETRANGE, TRUE, MAKELONG(0, 1000));
            SendMessage(hGain, TBM_SETTICFREQ, 100, 0);

            // Q slider
            HWND hQ = CreateWindow(
                _T("msctls_trackbar32"), _T(""),
                WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS | TBS_HORZ | TBS_TRANSPARENTBKGND,
                185, 210 + i * 22, 70, 24, hDlg, (HMENU)IDC_BAND_Q[i], NULL, NULL);
            SendMessage(hQ, TBM_SETRANGE, TRUE, MAKELONG(0, 1000));
            SendMessage(hQ, TBM_SETTICFREQ, 100, 0);
        }

        populateFromConfig();
        return TRUE;

    case WM_HSCROLL:
        if ((HWND)lParam == g_hSliderPreamp ||
            (HWND)lParam == g_hSliderVolume) {
            applyToConfig();
        }
        // Band sliders
        for (int i = 0; i < 10; i++) {
            if ((HWND)lParam == GetDlgItem(hDlg, IDC_BAND_GAIN[i]) ||
                (HWND)lParam == GetDlgItem(hDlg, IDC_BAND_Q[i])) {
                applyToConfig();
                break;
            }
        }
        return TRUE;

    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_CHECK_BYPASS ||
            LOWORD(wParam) == IDC_CHECK_LIMITER ||
            LOWORD(wParam) == IDC_EDIT_PREAMP ||
            LOWORD(wParam) == IDC_EDIT_VOLUME) {
            applyToConfig();
        }
        // Band checkboxes
        for (int i = 0; i < 10; i++) {
            if (LOWORD(wParam) == IDC_BAND_CHECK[i]) {
                applyToConfig();
                break;
            }
        }
        return TRUE;

    case WM_CLOSE:
        EndDialog(hDlg, 0);
        return TRUE;
    }
    return FALSE;
}

int APIENTRY _tWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPTSTR lpCmdLine, int nCmdShow) {
    // Load config if present
    TCHAR path[MAX_PATH];
    GetPrivateProfileString(_T("Sonorous"), _T("Path"), DEFAULT_CONFIG_PATH, path, MAX_PATH, _T(""));
    // (simple: just use default path)

    DialogBox(hInstance, MAKEINTRESOURCE(IDD_MAIN_DIALOG), NULL, DialogProc);
    return 0;
}
