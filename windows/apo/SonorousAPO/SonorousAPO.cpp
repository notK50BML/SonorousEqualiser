/*
    Sonorous Equaliser - SonorousAPO
    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "SonorousAPO.h"

#include <initguid.h>
#include <audioenginebaseapo.h>
#include <audioengineextensionapo.h>

#include <windows.h>

using namespace sonorous;

long SonorousAPO::instCount = 0;

// Registration properties handed to RegisterAPO() during DllRegisterServer.
// APO_FLAG_INPLACE lets the engine hand us the same buffer for input and output.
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
}

SonorousAPO::~SonorousAPO()
{
    engine.stop();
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

    // The biquad cascade is zero-latency (IIR filters processed sample by sample).
    *pTime = 0;
    return S_OK;
}

std::wstring SonorousAPO::resolveConfigPath()
{
    // Optional override: HKLM\SOFTWARE\SonorousEqualiser\ConfigPath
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

HRESULT SonorousAPO::Initialize(UINT32 cbDataSize, BYTE* pbyData)
{
    // The engine passes one of the APOInitSystemEffects{,2,3} structs. M1 reads
    // nothing from them (per-device configuration arrives with the M3 UI), but
    // the struct sizes are validated so bad calls fail loudly.
    if ((pbyData == NULL) != (cbDataSize == 0))
        return E_INVALIDARG;

    if (pbyData != NULL)
    {
        const APOInitBaseStruct* init = reinterpret_cast<const APOInitBaseStruct*>(pbyData);
        if (init->cbSize < sizeof(APOInitBaseStruct))
            return E_INVALIDARG;
    }

    // Restart the config watcher (Initialize can be called more than once).
    engine.stop();
    engine.start(resolveConfigPath());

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

    // Cache the format so the engine can design its filters.
    UNCOMPRESSEDAUDIOFORMAT format;
    hr = ppInputConnections[0]->pFormat->GetUncompressedAudioFormat(&format);
    if (FAILED(hr))
        return hr;

    engine.setFormat(format.fFramesPerSecond, format.dwSamplesPerFrame);
    return hr;
}

HRESULT SonorousAPO::UnlockForProcess()
{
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
            // Silence stays silence; just honour the buffer contract.
            if (inputFrames != outputFrames)
                memset(outputFrames, 0, (size_t)frameCount * m_u32SamplesPerFrame * sizeof(float));
            ppOutputConnections[0]->u32BufferFlags = BUFFER_SILENT;
        }
        else
        {
            // In-place flag means the buffers usually match; process where we are
            // and copy only if the engine handed us separate buffers.
            engine.process(inputFrames, frameCount, m_u32SamplesPerFrame);
            if (outputFrames != inputFrames)
                memcpy(outputFrames, inputFrames, (size_t)frameCount * m_u32SamplesPerFrame * sizeof(float));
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
