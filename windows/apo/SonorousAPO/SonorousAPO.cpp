/*
    Sonorous Equaliser - SonorousAPO
    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#define INITGUID
#include "SonorousAPO.h"

#include <new>
#include <string>
#include <propvarutil.h>
#include <oleauto.h>

using namespace sonorous;

long SonorousAPO::instCount = 0;

const CRegAPOProperties<1> SonorousAPO::regPostMixProperties(
    __uuidof(SonorousPostMix), L"SonorousAPO", L"Copyright (C) 2026 notk50bml", 1, 0,
    __uuidof(IAudioProcessingObject),
    (APO_FLAG)(APO_FLAG_FRAMESPERSECOND_MUST_MATCH | APO_FLAG_BITSPERSAMPLE_MUST_MATCH | APO_FLAG_INPLACE));

const CRegAPOProperties<1> SonorousAPO::regPreMixProperties(
    __uuidof(SonorousPreMix), L"SonorousAPO", L"Copyright (C) 2026 notk50bml", 1, 0,
    __uuidof(IAudioProcessingObject),
    (APO_FLAG)(APO_FLAG_FRAMESPERSECOND_MUST_MATCH | APO_FLAG_BITSPERSAMPLE_MUST_MATCH | APO_FLAG_INPLACE));

SonorousAPO::SonorousAPO(IUnknown* pUnkOuter)
    : CBaseAudioProcessingObject(regPostMixProperties)
{
    refCount = 1;
    if (pUnkOuter != NULL)
        this->pUnkOuter = pUnkOuter;
    else
        this->pUnkOuter = reinterpret_cast<IUnknown*>(static_cast<INonDelegatingUnknown*>(this));

    InterlockedIncrement(&instCount);

    childAPO = NULL;
    childRT = NULL;
    childCfg = NULL;
    allowSilentBufferModification = false;
}

SonorousAPO::~SonorousAPO()
{
    resetChild();
    InterlockedDecrement(&instCount);
}

HRESULT SonorousAPO::QueryInterface(const IID& iid, void** ppv)
{
    return pUnkOuter->QueryInterface(iid, ppv);
}

ULONG SonorousAPO::AddRef()
{
    return pUnkOuter->AddRef();
}

ULONG SonorousAPO::Release()
{
    return pUnkOuter->Release();
}

HRESULT SonorousAPO::GetLatency(HNSTIME* pTime)
{
    if (!pTime)
        return E_POINTER;
    if (!m_bIsLocked)
        return APOERR_ALREADY_UNLOCKED;

    *pTime = 0;
    if (childAPO)
        childAPO->GetLatency(pTime);
    return S_OK;
}

std::wstring SonorousAPO::resolveConfigPath()
{
    wchar_t path[MAX_PATH] = L"";
    DWORD size = sizeof(path) / sizeof(wchar_t);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\SonorousEqualiser", L"ConfigPath",
            RRF_RT_REG_SZ, NULL, path, &size) == ERROR_SUCCESS && path[0] != L'\0')
    {
        return std::wstring(path);
    }

    wchar_t programData[MAX_PATH] = L"";
    if (GetEnvironmentVariableW(L"ProgramData", programData, MAX_PATH) == 0)
        wcscpy_s(programData, L"C:\\ProgramData");
    return std::wstring(programData) + L"\\SonorousEqualiser\\config.txt";
}

std::wstring SonorousAPO::configPathForDevice(const std::wstring& deviceGuid)
{
    // Build path: same directory as config.txt, but named config-{deviceGuid}.txt
    std::wstring defaultPath = resolveConfigPath();
    size_t lastSlash = defaultPath.find_last_of(L"\\/");
    if (lastSlash != std::wstring::npos)
    {
        std::wstring dir = defaultPath.substr(0, lastSlash + 1);
        return dir + L"config-" + deviceGuid + L".txt";
    }
    return defaultPath + L"-" + deviceGuid + L".txt";
}

std::wstring SonorousAPO::childBackupKeyPath(const std::wstring& deviceGuid)
{
    return L"SOFTWARE\\SonorousEqualiser\\ChildAPOs\\" + deviceGuid;
}

HRESULT SonorousAPO::createChildAPO(const APOInitSystemEffects* init)
{
    if (init == NULL || init->pAPOEndpointProperties == NULL)
        return S_OK;

    PROPVARIANT var;
    PropVariantInit(&var);
    HRESULT hr = init->pAPOEndpointProperties->GetValue(PKEY_AudioEndpoint_GUID, &var);
    if (FAILED(hr))
        return hr;

    std::wstring deviceGuid = var.pwszVal;
    PropVariantClear(&var);

    // Store the device GUID for per-device config
    m_deviceGuid = deviceGuid;

    std::wstring backupPath = childBackupKeyPath(deviceGuid);
    wchar_t childGuidStr[128] = L"";
    DWORD size = sizeof(childGuidStr);
    LONG regResult = RegGetValueW(HKEY_LOCAL_MACHINE, backupPath.c_str(), L"PostMix",
            RRF_RT_REG_SZ, NULL, childGuidStr, &size);
    if (regResult != ERROR_SUCCESS || childGuidStr[0] == L'\0')
    {
        return S_OK;
    }

    GUID childGuid;
    hr = CLSIDFromString(childGuidStr, &childGuid);
    if (FAILED(hr))
        return S_OK;

    hr = CoCreateInstance(
        childGuid, NULL, CLSCTX_INPROC_SERVER, __uuidof(IAudioProcessingObject), (void**) &childAPO);
    if (FAILED(hr))
    {
        childAPO = NULL;
        return S_OK;
    }

    hr = childAPO->QueryInterface(__uuidof(IAudioProcessingObjectRT), (void**) &childRT);
    if (FAILED(hr))
        childRT = NULL;

    hr = childAPO->QueryInterface(__uuidof(IAudioProcessingObjectConfiguration), (void**) &childCfg);
    if (FAILED(hr))
        childCfg = NULL;

    if (childAPO)
    {
        hr = childAPO->Initialize(init->APOInit.cbSize, (BYTE*)init);
        if (FAILED(hr))
        {
            resetChild();
        }
    }

    return hr;
}

void SonorousAPO::resetChild()
{
    if (childAPO != NULL)
    {
        childAPO->Release();
        childAPO = NULL;
    }
    if (childRT != NULL)
    {
        childRT->Release();
        childRT = NULL;
    }
    if (childCfg != NULL)
    {
        childCfg->Release();
        childCfg = NULL;
    }
}

HRESULT SonorousAPO::Initialize(UINT32 cbDataSize, BYTE* pbyData)
{
    if ((pbyData == NULL) != (cbDataSize == 0))
        return E_INVALIDARG;

    if (pbyData != NULL)
    {
        const APOInitSystemEffects* init = reinterpret_cast<const APOInitSystemEffects*>(pbyData);
        if (init->pAPOEndpointProperties != NULL)
        {
            createChildAPO(init);
        }
    }

    // Load config for this device: try device-specific config first,
    // fall back to the global config.txt.
    std::wstring configPath = resolveConfigPath();
    if (!m_deviceGuid.empty())
    {
        std::wstring devicePath = configPathForDevice(m_deviceGuid);
        // Check if device-specific config exists
        WIN32_FIND_DATAW findData;
        HANDLE hFind = FindFirstFileW(devicePath.c_str(), &findData);
        if (hFind != INVALID_HANDLE_VALUE)
        {
            FindClose(hFind);
            configPath = devicePath;
        }
    }

    engine.stop();
    engine.loadConfig(configPath.c_str());

    m_bIsInitialized = true;
    return S_OK;
}

HRESULT SonorousAPO::LockForProcess(UINT32 u32NumInputConnections,
    APO_CONNECTION_DESCRIPTOR** ppInputConnections, UINT32 u32NumOutputConnections,
    APO_CONNECTION_DESCRIPTOR** ppOutputConnections)
{
    HRESULT hr = CBaseAudioProcessingObject::LockForProcess(
        u32NumInputConnections, ppInputConnections, u32NumOutputConnections, ppOutputConnections);
    if (FAILED(hr))
        return hr;

    UNCOMPRESSEDAUDIOFORMAT format;
    hr = ppInputConnections[0]->pFormat->GetUncompressedAudioFormat(&format);
    if (FAILED(hr))
        return hr;

    if (childCfg)
    {
        hr = childCfg->LockForProcess(
            u32NumInputConnections, ppInputConnections, u32NumOutputConnections, ppOutputConnections);
        if (FAILED(hr))
            return hr;
    }

    return hr;
}

HRESULT SonorousAPO::UnlockForProcess()
{
    if (childCfg)
    {
        HRESULT hr = childCfg->UnlockForProcess();
        if (FAILED(hr))
            return hr;
    }
    return CBaseAudioProcessingObject::UnlockForProcess();
}

#pragma AVRT_CODE_BEGIN
void SonorousAPO::APOProcess(UINT32 u32NumInputConnections, APO_CONNECTION_PROPERTY** ppInputConnections,
    UINT32 u32NumOutputConnections, APO_CONNECTION_PROPERTY** ppOutputConnections)
{
    UNREFERENCED_PARAMETER(u32NumInputConnections);
    UNREFERENCED_PARAMETER(u32NumOutputConnections);

    switch (ppInputConnections[0]->u32BufferFlags)
    {
    case BUFFER_VALID:
    case BUFFER_SILENT: {
        float* inputFrames = reinterpret_cast<float*>(ppInputConnections[0]->pBuffer);
        float* outputFrames = reinterpret_cast<float*>(ppOutputConnections[0]->pBuffer);
        const UINT32 frameCount = ppInputConnections[0]->u32ValidFrameCount;

        if (ppInputConnections[0]->u32BufferFlags == BUFFER_SILENT)
        {
            if (inputFrames != outputFrames)
                memset(outputFrames, 0, (size_t)frameCount * m_u32SamplesPerFrame * sizeof(float));
            ppOutputConnections[0]->u32BufferFlags = BUFFER_SILENT;
        }
        else
        {
            if (childRT)
            {
                childRT->APOProcess(
                    u32NumInputConnections, ppInputConnections,
                    u32NumOutputConnections, ppOutputConnections);
                engine.process(outputFrames, outputFrames, frameCount);
            }
            else
            {
                if (outputFrames != inputFrames)
                    memcpy(outputFrames, inputFrames, (size_t)frameCount * m_u32SamplesPerFrame * sizeof(float));
            }
            ppOutputConnections[0]->u32BufferFlags = BUFFER_VALID;
        }

        ppOutputConnections[0]->u32ValidFrameCount = frameCount;
        break;
    }
    default:
        break;
    }
}
#pragma AVRT_CODE_END

HRESULT SonorousAPO::NonDelegatingQueryInterface(const IID& iid, void** ppv)
{
    if (iid == __uuidof(IUnknown))
        *ppv = static_cast<INonDelegatingUnknown*>(this);
    else if (iid == __uuidof(IAudioProcessingObject))
        *ppv = static_cast<IAudioProcessingObject*>(this);
    else if (iid == __uuidof(IAudioProcessingObjectRT))
        *ppv = static_cast<IAudioProcessingObjectRT*>(this);
    else if (iid == __uuidof(IAudioProcessingObjectConfiguration))
        *ppv = static_cast<IAudioProcessingObjectConfiguration*>(this);
    else if (iid == __uuidof(IAudioSystemEffects))
        *ppv = static_cast<IAudioSystemEffects*>(this);
    else
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    reinterpret_cast<IUnknown*>(*ppv)->AddRef();
    return S_OK;
}

ULONG SonorousAPO::NonDelegatingAddRef()
{
    return InterlockedIncrement(&refCount);
}

ULONG SonorousAPO::NonDelegatingRelease()
{
    if (InterlockedDecrement(&refCount) == 0)
    {
        delete this;
        return 0;
    }
    return refCount;
}
 
 / /   B u i l d :    
 / /   B U I L D _ C H E C K :    
 