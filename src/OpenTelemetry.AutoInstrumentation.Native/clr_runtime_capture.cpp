// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#include "clr_runtime_capture.h"
#if defined(_WIN32) && defined(_M_AMD64)
#include "suspension_guards.h"
#endif
#include "logger.h"

namespace ProfilerStackCapture
{

#if defined(_WIN32) && defined(_M_AMD64)
ClrRuntimeCapture::ClrRuntimeCapture(IProfilerApi* profilerApi, std::chrono::milliseconds probeTimeout)
    : ClrRuntimeCapture(profilerApi, probeTimeout, {})
{
}

ClrRuntimeCapture::ClrRuntimeCapture(IProfilerApi*             profilerApi,
                                     std::chrono::milliseconds probeTimeout,
                                     const ThreadOperations&   threadOperations)
    : profilerApi_(profilerApi)
    , threadOperations_(threadOperations)
    , stackWalkGuard_(std::make_unique<StackWalkGuard>(profilerApi, probeTimeout, probeTimeout, threadOperations))
#if defined(_M_AMD64)
    , nativeWalk_(std::make_unique<SafeNativeWalkService>(profilerApi))
#endif
{
}
#else
ClrRuntimeCapture::ClrRuntimeCapture(IProfilerApi* profilerApi, std::chrono::milliseconds) : profilerApi_(profilerApi)
{
}
#endif

HRESULT ClrRuntimeCapture::SuspendRuntime()
{
#if defined(_WIN32) && defined(_M_AMD64)
    if (resumeFailed_)
    {
        return E_FAIL;
    }
#endif
    if (profilerApi_ == nullptr)
    {
        return E_FAIL;
    }

    HRESULT hr = profilerApi_->SuspendRuntime();
    if (FAILED(hr))
    {
        trace::Logger::Error("[ClrRuntimeCapture] SuspendRuntime failed. HRESULT=", trace::HResultStr(hr));
        return hr;
    }
#if defined(_WIN32) && defined(_M_AMD64)
    if (!stackWalkGuard_->ScheduleCloseHandleProbe())
    {
        ResumeRuntime();
        return E_FAIL;
    }

    const StackWalkGuard::ProbeResult probeResult = stackWalkGuard_->AwaitProbeResult();
    if (probeResult != StackWalkGuard::ProbeResult::Success)
    {
        ResumeRuntime();
        trace::Logger::Debug("[ClrRuntimeCapture] Runtime CloseHandle probe failed: ",
                             StackWalkGuard::ProbeResultName(probeResult));
        return E_FAIL;
    }
#endif
    return hr;
}

bool ClrRuntimeCapture::IsReady() noexcept
{
#if defined(_WIN32) && defined(_M_AMD64)
    return stackWalkGuard_ != nullptr && stackWalkGuard_->WaitForInitialization();
#else
    return true;
#endif
}

void ClrRuntimeCapture::ResumeRuntime() noexcept
{
    if (profilerApi_ == nullptr)
    {
        return;
    }
    HRESULT hr = profilerApi_->ResumeRuntime();
#if defined(_WIN32) && defined(_M_AMD64)
    resumeFailed_ = resumeFailed_ || FAILED(hr);
#endif
    if (FAILED(hr))
    {
        trace::Logger::Error("[ClrRuntimeCapture] ResumeRuntime failed. HRESULT=", trace::HResultStr(hr));
    }
}

void ClrRuntimeCapture::RequestShutdown() noexcept
{
#if defined(_WIN32) && defined(_M_AMD64)
    if (stackWalkGuard_ != nullptr)
    {
        stackWalkGuard_->RequestShutdown();
    }
#endif
}

void ClrRuntimeCapture::WaitForShutdown() noexcept
{
#if defined(_WIN32) && defined(_M_AMD64)
    if (stackWalkGuard_ != nullptr)
    {
        stackWalkGuard_->WaitForShutdown();
    }
#endif
}

HRESULT ClrRuntimeCapture::CaptureStack(ThreadID managedThreadId, StackSnapshotCallbackContext* clientData)
{
    if (clientData == nullptr)
    {
        return E_INVALIDARG;
    }

    HRESULT hr = profilerApi_->DoStackSnapshotUnseeded(managedThreadId, clientData);
    if (SUCCEEDED(hr) || clientData->cancellationRequested)
    {
        return hr;
    }

#if defined(_WIN32) && defined(_M_AMD64)
    trace::Logger::Debug("[ClrRuntimeCapture] Seedless DSS failed. ManagedID=", managedThreadId,
                         ", HRESULT=", trace::HResultStr(hr), " - attempting native walk fallback");

    DWORD   osThreadId = 0;
    HRESULT osHr       = profilerApi_->GetThreadInfo(managedThreadId, &osThreadId);
    if (FAILED(osHr) || osThreadId == 0)
    {
        trace::Logger::Debug("[ClrRuntimeCapture] GetThreadInfo failed for native walk. ManagedID=", managedThreadId,
                             ", HRESULT=", trace::HResultStr(osHr));
        return hr;
    }

    ThreadHandle fallbackHandle(threadOperations_);
    if (!fallbackHandle.Open(osThreadId))
        return hr;

    try
    {
        ThreadGuard target(fallbackHandle, resumeFailed_);
        if (!target.IsAcquired())
            throw StackWalkGuard::ProbeResult::Failed;

        if (!stackWalkGuard_->ScheduleCloseHandleProbe())
            throw StackWalkGuard::ProbeResult::Failed;
        if (auto result = stackWalkGuard_->AwaitProbeResult(); result != StackWalkGuard::ProbeResult::Success)
            throw result;

        // Capture target CONTEXT locally. Hazard-free: GetThreadContext on a
        // suspended thread acquires no shared CS we care about.
        CONTEXT ctx{};
        ctx.ContextFlags = CONTEXT_FULL;
        if (!target.GetContext(ctx))
            throw StackWalkGuard::ProbeResult::Failed;

        // RTL frame-0 probe. On hazard, both ctx and frame0 are documented
        // as stale and MUST NOT be consumed.
        continuous_profiler::CapturedFrame frame0{};
        if (!stackWalkGuard_->ScheduleRtlFrame0Probe(&ctx, &frame0))
            throw StackWalkGuard::ProbeResult::Failed;

        if (auto result = stackWalkGuard_->AwaitRtlFrame0ProbeResult(); result != StackWalkGuard::ProbeResult::Success)
            throw result;

        // Target remains suspended for the duration of the walk. ThreadGuard
        // is the suspension contract by construction.
        hr = nativeWalk_->ContinueFromProbedFrame0(target, managedThreadId, ctx, frame0, clientData);
    }
    catch (StackWalkGuard::ProbeResult result)
    {
        clientData->cancellationRequested = true;
        trace::Logger::Debug("[ClrRuntimeCapture] Native walk abandoned. ManagedID=", managedThreadId,
                             ", OsID=", osThreadId, ", Reason=", StackWalkGuard::ProbeResultName(result));
    }
    if (resumeFailed_)
    {
        clientData->cancellationRequested = true;
    }
    return hr;
#else
    return hr;
#endif
}

} // namespace ProfilerStackCapture
