/*
    Sonorous Equaliser - ClassFactory
    Copyright (C) 2026 notk50bml
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <Unknwn.h>

class ClassFactory : public IClassFactory
{
public:
    ClassFactory();

    // IUnknown
    HRESULT __stdcall QueryInterface(const IID& iid, void** ppv);
    ULONG __stdcall AddRef();
    ULONG __stdcall Release();

    // IClassFactory
    HRESULT __stdcall CreateInstance(IUnknown* pUnknownOuter, const IID& iid, void** ppv);
    HRESULT __stdcall LockServer(BOOL bLock);

    static long lockCount;

private:
    long refCount;
};
