// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#include "profiler_api.h"
#include "com_ptr.h"
#include <corhlpr.h>
#include <corprof.h>

namespace ProfilerStackCapture
{

HRESULT StackSnapshotCallbackContext::InvokeCallback() noexcept
{
    // Keep exception handling in one compiled boundary for both CLR callbacks
    // and native frame consumers. A thrown exception cancels the capture.
    try
    {
        const auto result = callback(this);
        if (result == S_FALSE)
        {
            cancellationRequested = true;
        }
        return result;
    }
    catch (...)
    {
        cancellationRequested = true;
        return S_FALSE;
    }
}

// -- PIMPL implementation - all COM details hidden here -----------------------

struct ProfilerApiAdapter::Impl
{
    ICorProfilerInfo2*         profilerInfo;
    ComPtr<ICorProfilerInfo4>  profilerInfo4;
    ComPtr<ICorProfilerInfo10> profilerInfo10;

    explicit Impl(ICorProfilerInfo2* info) : profilerInfo(info)
    {
        // QI for ICorProfilerInfo10 (.NET Core 3.0+ / .NET 5+).
        // Fails gracefully on .NET Framework and older runtimes -
        // SuspendRuntime/ResumeRuntime will return E_NOTIMPL.
        if (profilerInfo)
        {
            profilerInfo->QueryInterface(__uuidof(ICorProfilerInfo4),
                                         reinterpret_cast<void**>(profilerInfo4.GetAddressOf()));
            profilerInfo->QueryInterface(__uuidof(ICorProfilerInfo10),
                                         reinterpret_cast<void**>(profilerInfo10.GetAddressOf()));
        }
    }

    Impl(const Impl&)            = delete;
    Impl& operator=(const Impl&) = delete;
};

// -- Public API delegates to Impl ---------------------------------------------

ProfilerApiAdapter::ProfilerApiAdapter(ICorProfilerInfo2* profilerInfo) : pImpl_(std::make_unique<Impl>(profilerInfo))
{
}

ProfilerApiAdapter::~ProfilerApiAdapter() = default;

HRESULT ProfilerApiAdapter::DoStackSnapshot(ThreadID              threadId,
                                            StackSnapshotCallback callback,
                                            DWORD                 infoFlags,
                                            void*                 clientData,
                                            BYTE*                 context,
                                            ULONG                 contextSize)
{
    if (!pImpl_->profilerInfo || !callback)
        return E_INVALIDARG;
    return pImpl_->profilerInfo->DoStackSnapshot(threadId, callback, infoFlags, clientData, context, contextSize);
}

HRESULT ProfilerApiAdapter::GetThreadInfo(ThreadID managedThreadId, DWORD* osThreadId)
{
    if (!pImpl_->profilerInfo || !osThreadId)
        return E_INVALIDARG;
    return pImpl_->profilerInfo->GetThreadInfo(managedThreadId, osThreadId);
}

HRESULT ProfilerApiAdapter::GetFunctionFromIP(LPCBYTE ip, FunctionID* pFunctionId)
{
    if (!pImpl_->profilerInfo || !ip || !pFunctionId)
        return E_INVALIDARG;
    return pImpl_->profilerInfo->GetFunctionFromIP(ip, pFunctionId);
}

HRESULT ProfilerApiAdapter::InitializeCurrentThread()
{
    if (!pImpl_->profilerInfo4)
        return E_NOINTERFACE;
    return pImpl_->profilerInfo4->InitializeCurrentThread();
}

HRESULT ProfilerApiAdapter::SuspendRuntime()
{
    if (!pImpl_->profilerInfo10)
        return E_NOTIMPL;
    return pImpl_->profilerInfo10->SuspendRuntime();
}

HRESULT ProfilerApiAdapter::ResumeRuntime()
{
    if (!pImpl_->profilerInfo10)
        return E_NOTIMPL;
    return pImpl_->profilerInfo10->ResumeRuntime();
}

} // namespace ProfilerStackCapture
