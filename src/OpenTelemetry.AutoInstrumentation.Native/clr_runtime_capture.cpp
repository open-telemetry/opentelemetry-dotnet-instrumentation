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
    if (IsTerminallyFaulted())
    {
        return E_FAIL;
    }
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
    auto probeResult = StackWalkGuard::ProbeResult::Failed;
    try
    {
        probeResult = stackWalkGuard_->ProbeCloseHandle();
    }
    catch (...)
    {
        // RuntimeGuard has not finished constructing yet.
        ResumeRuntime();
        throw;
    }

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
    HRESULT hr    = profilerApi_->ResumeRuntime();
    resumeFailed_ = resumeFailed_ || FAILED(hr);
    if (FAILED(hr))
    {
        trace::Logger::Error("[ClrRuntimeCapture] ResumeRuntime failed. HRESULT=", trace::HResultStr(hr));
    }
}

bool ClrRuntimeCapture::CanStartCapture() const noexcept
{
#if defined(_WIN32) && defined(_M_AMD64)
    return stackWalkGuard_ != nullptr && stackWalkGuard_->IsIdle();
#else
    return true;
#endif
}

bool ClrRuntimeCapture::WaitForCaptureReady() noexcept
{
#if defined(_WIN32) && defined(_M_AMD64)
    return stackWalkGuard_ != nullptr && stackWalkGuard_->WaitForCaptureReady();
#else
    return true;
#endif
}

bool ClrRuntimeCapture::IsTerminallyFaulted() const noexcept
{
#if defined(_WIN32) && defined(_M_AMD64)
    if (stackWalkGuard_ != nullptr && stackWalkGuard_->HasCloseFailed())
        return true;
#endif
    return resumeFailed_ || handlesAbandoned_;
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

bool ClrRuntimeCapture::WaitForShutdown() noexcept
{
#if defined(_WIN32) && defined(_M_AMD64)
    return StackWalkGuard::WaitForShutdown(stackWalkGuard_);
#else
    return true;
#endif
}

HRESULT ClrRuntimeCapture::CaptureStack(ThreadID managedThreadId, StackSnapshotCallbackContext* clientData)
{
    if (clientData == nullptr)
    {
        return E_INVALIDARG;
    }
    if (IsTerminallyFaulted())
    {
        clientData->cancellationRequested = true;
        return E_ABORT;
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

    ThreadCaptureHandle fallbackHandle(osThreadId, threadOperations_);
    if (!fallbackHandle)
        return fallbackHandle.Status();

    using ProbeResult   = StackWalkGuard::ProbeResult;
    using CloseResult   = StackWalkGuard::CloseResult;
    using CleanupResult = ThreadHandleCleanupResult;
    // A failed context acquisition can leave an unprobed suspension under
    // the outer CLR suspension. Use the worker after the target resumes.
    ThreadCaptureState state(ThreadCaptureState::ContextFailureCleanup::Worker);
    auto               walkProbeResult = ProbeResult::Success;
    const auto         captureFallback = [&]() -> HRESULT
    {
        ThreadSuspensionGuard target(fallbackHandle, state);
        if (!target)
            return target.Status();
        if (!stackWalkGuard_->ProbeCloseHandle(state))
            return S_FALSE;

        CONTEXT                            ctx = target.Context();
        continuous_profiler::CapturedFrame frame0{};
        walkProbeResult = stackWalkGuard_->ScheduleRtlFrame0Probe(&ctx, &frame0)
                              ? stackWalkGuard_->AwaitRtlFrame0ProbeResult()
                              : ProbeResult::Failed;
        if (walkProbeResult != ProbeResult::Success)
            return E_ABORT;

        return nativeWalk_->ContinueFromProbedFrame0(target, managedThreadId, ctx, frame0, clientData);
    };

    const auto settle = [&]() noexcept
    {
        const auto cleanup = SettleThreadHandles(state, *stackWalkGuard_, fallbackHandle);
        handlesAbandoned_ |= cleanup == CleanupResult::Failed;
        return cleanup;
    };
    try
    {
        hr = captureFallback();
    }
    catch (...)
    {
        settle();
        throw;
    }

    const auto cleanup     = settle();
    const auto closeResult = cleanup == CleanupResult::Posted ? stackWalkGuard_->WaitForClose() : CloseResult::Closed;
    handlesAbandoned_ |= closeResult == CloseResult::Failed;
    if (handlesAbandoned_ || closeResult != CloseResult::Closed)
    {
        clientData->cancellationRequested = true;
        return E_ABORT;
    }
    if (walkProbeResult != ProbeResult::Success)
    {
        clientData->cancellationRequested = true;
        trace::Logger::Debug("[ClrRuntimeCapture] Native walk abandoned. ManagedID=", managedThreadId,
                             ", OsID=", osThreadId, ", Reason=", StackWalkGuard::ProbeResultName(walkProbeResult));
        return E_ABORT;
    }
    return hr;
#else
    return hr;
#endif
}

} // namespace ProfilerStackCapture
