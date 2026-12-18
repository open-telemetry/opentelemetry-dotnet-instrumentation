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
    , cohortBudget_(probeTimeout)
    , threadOperations_(threadOperations)
    , stackWalkGuard_(std::make_unique<StackWalkGuard>(profilerApi, probeTimeout, threadOperations))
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

ClrRuntimeCapture::~ClrRuntimeCapture()
{
    RequestShutdown();
    WaitForShutdown();
}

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

#if defined(_WIN32) && defined(_M_AMD64)
    if (!stackWalkGuard_->BeginCohort())
        return E_FAIL;
#endif

    HRESULT hr;
    try
    {
        hr = profilerApi_->SuspendRuntime();
    }
    catch (...)
    {
#if defined(_WIN32) && defined(_M_AMD64)
        stackWalkGuard_->EndCohort();
#endif
        throw;
    }
    if (FAILED(hr))
    {
#if defined(_WIN32) && defined(_M_AMD64)
        stackWalkGuard_->EndCohort();
#endif
        trace::Logger::Error("[ClrRuntimeCapture] SuspendRuntime failed. HRESULT=", trace::HResultStr(hr));
    }
    return hr;
}

HRESULT ClrRuntimeCapture::PrepareCohort(CaptureDeadline deadline)
{
#if defined(_WIN32) && defined(_M_AMD64)
    if (!stackWalkGuard_->IsCloseHandleProbeEnabled())
        return S_OK;

    return stackWalkGuard_->PostCloseHandleProbe(deadline) &&
                   stackWalkGuard_->AwaitProbeResult(deadline) == StackWalkGuard::ProbeResult::Success
               ? S_OK
               : E_FAIL;
#else
    (void)deadline;
    return S_OK;
#endif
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
    if (FAILED(hr))
    {
        resumeFailed_.store(true);
#if defined(_WIN32) && defined(_M_AMD64)
        stackWalkGuard_->StopAfterResumeFailure();
#endif
        // The runtime may still be suspended. Leave without entering the logger.
        return;
    }
#if defined(_WIN32) && defined(_M_AMD64)
    stackWalkGuard_->EndCohort();
#endif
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
    if (stackWalkGuard_ != nullptr && stackWalkGuard_->HasFailed())
        return true;
#endif
    return resumeFailed_.load();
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
#elif defined(_WIN32)
    return !resumeFailed_.load();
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
    const auto deadline  = clientData->deadline;
    const auto endCohort = [&]() -> HRESULT
    {
        clientData->endCohortRequested = true;
        return S_FALSE;
    };
    if (std::chrono::steady_clock::now() >= deadline)
        return endCohort();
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

    if (std::chrono::steady_clock::now() >= deadline)
        return endCohort();
    RequestGuard request(*stackWalkGuard_);
    if (!request)
        return endCohort();
    HANDLE handle = nullptr;
    if (const auto status = request.Open(osThreadId, handle); status != S_OK)
        return status;
    if (std::chrono::steady_clock::now() >= deadline)
        return endCohort();

    ThreadSuspensionGuard target(handle, threadOperations_, request.SuspensionState());
    if (!target)
        return target.Status();

    using ProbeResult = StackWalkGuard::ProbeResult;
    CONTEXT ctx{};
    if (!stackWalkGuard_->PostThreadPreparation(request.BorrowHandles(), ctx, deadline))
        return endCohort();
    const auto prepared = stackWalkGuard_->AwaitProbeResult(deadline);
    if (prepared == ProbeResult::ThreadExited)
        return S_FALSE;

    continuous_profiler::CapturedFrame frame0{};
    if (prepared != ProbeResult::Success || !stackWalkGuard_->PostRtlFrame0Probe(ctx, frame0, deadline) ||
        stackWalkGuard_->AwaitProbeResult(deadline) != ProbeResult::Success)
        return endCohort();
    return nativeWalk_->ContinueFromProbedFrame0(target, managedThreadId, ctx, frame0, clientData);
#else
    return hr;
#endif
}

} // namespace ProfilerStackCapture
