/*
    Sonorous Equaliser - SonorousAPO
    A system-wide direct volume control equaliser, implemented as a
    Windows Audio Processing Object (APO).

    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later

    Class layout follows the plain-COM pattern used by user-mode APOs:
    CBaseAudioProcessingObject supplies format negotiation and locking;
    this class adds the EQ engine and its own non-delegating IUnknown.
*/

#pragma once

#include <audioenginebaseapo.h>
#include <audioengineextensionapo.h>
#include <BaseAudioProcessingObject.h>

#include "EqEngine.h"

/*
    Two CLSIDs are served by the same class (like Equalizer APO):
    - Post-mix (GFX/MFX) is the normal install slot for an output EQ.
    - Pre-mix (LFX/SFX) processes before mixing (per-stream); kept for
      completeness and future per-device handling.
*/
class __declspec(uuid("35FB69D4-C353-453E-ADE3-B821BBF67BBE")) SonorousPostMix;
class __declspec(uuid("F83BF4D7-707A-479F-B3D5-0DDFC7D3EDFE")) SonorousPreMix;

class INonDelegatingUnknown
{
public:
    virtual HRESULT __stdcall NonDelegatingQueryInterface(const IID& iid, void** ppv) = 0;
    virtual ULONG __stdcall NonDelegatingAddRef() = 0;
    virtual ULONG __stdcall NonDelegatingRelease() = 0;
    virtual ~INonDelegatingUnknown() {}
};

class SonorousAPO :
    public CBaseAudioProcessingObject,
    public IAudioSystemEffects,
    public INonDelegatingUnknown
{
public:
    explicit SonorousAPO(IUnknown* pUnkOuter);
    virtual ~SonorousAPO();

    // IUnknown (delegating - the engine may aggregate us)
    virtual HRESULT __stdcall QueryInterface(const IID& iid, void** ppv);
    virtual ULONG __stdcall AddRef();
    virtual ULONG __stdcall Release();

    // IAudioProcessingObject
    virtual HRESULT __stdcall GetLatency(HNSTIME* pTime);
    virtual HRESULT __stdcall Initialize(UINT32 cbDataSize, BYTE* pbyData);

    // IAudioProcessingObjectConfiguration
    virtual HRESULT __stdcall LockForProcess(UINT32 u32NumInputConnections,
        APO_CONNECTION_DESCRIPTOR** ppInputConnections, UINT32 u32NumOutputConnections,
        APO_CONNECTION_DESCRIPTOR** ppOutputConnections);
    virtual HRESULT __stdcall UnlockForProcess(void);

    // IAudioProcessingObjectRT (real-time thread - must not block or allocate)
    virtual void __stdcall APOProcess(UINT32 u32NumInputConnections,
        APO_CONNECTION_PROPERTY** ppInputConnections, UINT32 u32NumOutputConnections,
        APO_CONNECTION_PROPERTY** ppOutputConnections);

    // INonDelegatingUnknown
    virtual HRESULT __stdcall NonDelegatingQueryInterface(const IID& iid, void** ppv);
    virtual ULONG __stdcall NonDelegatingAddRef();
    virtual ULONG __stdcall NonDelegatingRelease();

    static long instCount;
    static const CRegAPOProperties<1> regPostMixProperties;
    static const CRegAPOProperties<1> regPreMixProperties;

private:
    static std::wstring resolveConfigPath();

    long refCount;
    IUnknown* pUnkOuter;
    sonorous::EqEngine engine;
};
