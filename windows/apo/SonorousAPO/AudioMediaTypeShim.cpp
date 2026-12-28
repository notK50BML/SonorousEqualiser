/*
    Sonorous Equaliser - AudioMediaTypeShim
    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later

    The SDK's AudioBaseProcessingObject.lib references the two IAudioMediaType
    factory functions that normally live in audiomediatypecrt.lib. We do not
    link that library because it is built with static ATL and drags in an
    atls.lib dependency (and with it, an ATL install requirement).

    These entry points are only reached when the audio engine asks the base APO
    to PROPOSE A MODIFIED format (the S_FALSE path of
    IsInputFormatSupported/IsOutputFormatSupported). Our APO processes 32-bit
    float in place and never renegotiates formats, so returning a failure here
    simply makes the engine settle on the already-accepted format.
*/

#include <audioenginebaseapo.h>

STDAPI CreateAudioMediaType(
    const WAVEFORMATEX* /* pAudioFormat */, UINT32 /* cbAudioFormatSize */,
    IAudioMediaType** /* ppIAudioMediaType */)
{
    return E_NOTIMPL;
}

STDAPI CreateAudioMediaTypeFromUncompressedAudioFormat(
    const UNCOMPRESSEDAUDIOFORMAT* /* pUncompressedAudioFormat */, IAudioMediaType** /* ppIAudioMediaType */)
{
    return E_NOTIMPL;
}
