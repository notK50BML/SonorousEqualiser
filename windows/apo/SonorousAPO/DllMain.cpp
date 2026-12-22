/*
    Sonorous Equaliser - DllMain
    Standard COM server plumbing plus APO self-registration via the SDK's
    RegisterAPO()/UnregisterAPO() helpers (audioenginebaseapo.h).

    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "ClassFactory.h"
#include "SonorousAPO.h"

#include <windows.h>
#include <cstdio>
#include <new>

static HINSTANCE g_hModule = NULL;

STDAPI DllRegisterServer();
STDAPI DllUnregisterServer();

BOOL WINAPI DllMain(HINSTANCE hModule, DWORD dwReason, void* lpReserved)
{
    UNREFERENCED_PARAMETER(lpReserved);
    if (dwReason == DLL_PROCESS_ATTACH)
        g_hModule = hModule;
    return TRUE;
}

STDAPI DllCanUnloadNow()
{
    if (SonorousAPO::instCount == 0 && ClassFactory::lockCount == 0)
        return S_OK;
    return S_FALSE;
}

STDAPI DllGetClassObject(const CLSID& clsid, const IID& iid, void** ppv)
{
    // One class serves both install slots; the init struct's CLSID says which.
    if (clsid != __uuidof(SonorousPostMix) && clsid != __uuidof(SonorousPreMix))
        return CLASS_E_CLASSNOTAVAILABLE;

    ClassFactory* factory = new (std::nothrow) ClassFactory();
    if (factory == NULL)
        return E_OUTOFMEMORY;

    HRESULT hr = factory->QueryInterface(iid, ppv);
    factory->Release();
    return hr;
}

static HRESULT registerClsid(const CLSID& clsid, const wchar_t* friendlyName)
{
    wchar_t guidString[64] = L"";
    if (StringFromGUID2(clsid, guidString, 64) == 0)
        return E_FAIL;

    wchar_t filename[MAX_PATH] = L"";
    if (GetModuleFileNameW(g_hModule, filename, MAX_PATH) == 0)
        return HRESULT_FROM_WIN32(GetLastError());

    wchar_t keyPath[256] = L"";
    swprintf_s(keyPath, L"SOFTWARE\\Classes\\CLSID\\%s", guidString);
    HKEY key = NULL;
    HRESULT hr = HRESULT_FROM_WIN32(RegCreateKeyExW(HKEY_LOCAL_MACHINE, keyPath, 0, NULL,
        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &key, NULL));
    if (FAILED(hr))
        return hr;

    RegSetValueExW(key, NULL, 0, REG_SZ, (const BYTE*)friendlyName,
        (DWORD)((wcslen(friendlyName) + 1) * sizeof(wchar_t)));

    HKEY inproc = NULL;
    hr = HRESULT_FROM_WIN32(RegCreateKeyExW(key, L"InprocServer32", 0, NULL,
        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &inproc, NULL));
    if (SUCCEEDED(hr))
    {
        RegSetValueExW(inproc, NULL, 0, REG_SZ, (const BYTE*)filename,
            (DWORD)((wcslen(filename) + 1) * sizeof(wchar_t)));
        const wchar_t* threadingModel = L"Both";
        RegSetValueExW(inproc, L"ThreadingModel", 0, REG_SZ, (const BYTE*)threadingModel,
            (DWORD)((wcslen(threadingModel) + 1) * sizeof(wchar_t)));
        RegCloseKey(inproc);
    }

    RegCloseKey(key);
    return hr;
}

static HRESULT unregisterClsid(const CLSID& clsid)
{
    wchar_t guidString[64] = L"";
    if (StringFromGUID2(clsid, guidString, 64) == 0)
        return E_FAIL;

    wchar_t keyPath[256] = L"";
    swprintf_s(keyPath, L"SOFTWARE\\Classes\\CLSID\\%s\\InprocServer32", guidString);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, keyPath);
    swprintf_s(keyPath, L"SOFTWARE\\Classes\\CLSID\\%s", guidString);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, keyPath);
    return S_OK;
}

STDAPI DllRegisterServer()
{
    // Writes HKLM\SOFTWARE\Classes\AudioEngine\AudioProcessingObjects\{clsid}
    HRESULT hr = RegisterAPO(SonorousAPO::regPostMixProperties);
    if (FAILED(hr))
    {
        UnregisterAPO(__uuidof(SonorousPostMix));
        return hr;
    }

    hr = RegisterAPO(SonorousAPO::regPreMixProperties);
    if (FAILED(hr))
    {
        UnregisterAPO(__uuidof(SonorousPostMix));
        UnregisterAPO(__uuidof(SonorousPreMix));
        return hr;
    }

    hr = registerClsid(__uuidof(SonorousPostMix), L"SonorousAPO Post-Mix Class");
    if (FAILED(hr))
    {
        DllUnregisterServer();
        return hr;
    }

    hr = registerClsid(__uuidof(SonorousPreMix), L"SonorousAPO Pre-Mix Class");
    if (FAILED(hr))
    {
        DllUnregisterServer();
        return hr;
    }

    return S_OK;
}

STDAPI DllUnregisterServer()
{
    unregisterClsid(__uuidof(SonorousPostMix));
    unregisterClsid(__uuidof(SonorousPreMix));

    UnregisterAPO(__uuidof(SonorousPostMix));
    UnregisterAPO(__uuidof(SonorousPreMix));
    return S_OK;
}
