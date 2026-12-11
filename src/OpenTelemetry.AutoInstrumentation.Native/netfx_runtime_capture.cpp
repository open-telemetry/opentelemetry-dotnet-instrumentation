// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#include "netfx_runtime_capture.h"

#if defined(_WIN32)

#include "logger.h"
#include "suspension_guards.h"

namespace ProfilerStackCapture
{

NetFxRuntimeCapture::NetFxRuntimeCapture(IProfilerApi* profilerApi, const NetFxCaptureOptions& options)
    : profilerApi_(profilerApi)
    , options_(options)
    , stackWalkGuard_(std::make_unique<StackWalkGuard>(profilerApi,
                                                       options.probeTimeout,
                                                       options.probeTimeout,
                                                       options.threadOperations))
#if defined(_M_AMD64)
    , nativeWalk_(std::make_unique<SafeNativeWalkService>(profilerApi))
#endif
{
    trace::Logger::Info(L"[NetFxRuntimeCapture] Initialized with canary prefix: ", options_.canaryNamePrefix);
}

bool NetFxRuntimeCapture::IsReady() noexcept
{
    return stackWalkGuard_ != nullptr && stackWalkGuard_->WaitForInitialization();
}

bool NetFxRuntimeCapture::CanStartCapture() const noexcept
{
    return stackWalkGuard_ != nullptr && stackWalkGuard_->IsIdle();
}

bool NetFxRuntimeCapture::WaitForCaptureReady() noexcept
{
    return stackWalkGuard_ != nullptr && stackWalkGuard_->WaitForCaptureReady();
}

bool NetFxRuntimeCapture::IsTerminallyFaulted() const noexcept
{
    return handlesAbandoned_ || (stackWalkGuard_ != nullptr && stackWalkGuard_->HasCloseFailed());
}

CanarySnapshot NetFxRuntimeCapture::SnapshotCanary() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return canary_;
}

HRESULT NetFxRuntimeCapture::CaptureStack(ThreadID managedThreadId, StackSnapshotCallbackContext* clientData)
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

    const CanarySnapshot canary = SnapshotCanary();
    if (!canary.IsValid())
    {
        // Canary not ready - expected only during startup. Skip this target;
        // the next target may observe the canary after it is elected.
        // TODO: permanently disable sampling if canary-not-ready persists
        // for more than 10 consecutive cycles.
        trace::Logger::Debug("[NetFxRuntimeCapture] No canary available; skipping. ManagedID=", managedThreadId);
        return S_FALSE;
    }
    if (canary.managedId == managedThreadId)
    {
        return S_FALSE; // never walk the canary itself
    }

    DWORD   osThreadId = 0;
    HRESULT hr         = profilerApi_->GetThreadInfo(managedThreadId, &osThreadId);
    if (FAILED(hr) || osThreadId == 0)
    {
        trace::Logger::Debug("[NetFxRuntimeCapture] GetThreadInfo failed. ManagedID=", managedThreadId,
                             ", HRESULT=", trace::HResultStr(hr));
        return FAILED(hr) ? hr : E_FAIL;
    }

    ThreadCaptureHandle targetHandle(osThreadId, options_.threadOperations);
    if (!targetHandle)
        return targetHandle.Status();

    ThreadCaptureHandle canaryHandle(canary.osId, options_.threadOperations);

    using ProbeResult   = StackWalkGuard::ProbeResult;
    using CloseResult   = StackWalkGuard::CloseResult;
    using CleanupResult = ThreadHandleCleanupResult;
    ThreadCaptureState state;
    auto               walkProbeResult = ProbeResult::Success;
    const auto         capture         = [&]() -> HRESULT
    {
        if (!canaryHandle)
            return canaryHandle.Status();

        ThreadSuspensionGuard target(targetHandle, state);
        if (!target)
            return target.Status();
        if (!stackWalkGuard_->ProbeCloseHandle(state))
            return S_FALSE;

        ThreadSuspensionGuard canaryGuard(canaryHandle, state);
        if (!canaryGuard)
            return canaryGuard.Status();
        if (!stackWalkGuard_->ProbeCloseHandle(state))
            return S_FALSE;

#if defined(_M_AMD64)
        // Frame zero classifies the stack and supplies the context for the walk.
        CONTEXT                            ctx = target.Context();
        continuous_profiler::CapturedFrame frame0{};
        walkProbeResult = stackWalkGuard_->ScheduleRtlFrame0Probe(&ctx, &frame0)
                              ? stackWalkGuard_->AwaitRtlFrame0ProbeResult()
                              : ProbeResult::Failed;
        if (walkProbeResult != ProbeResult::Success)
            return E_ABORT;
#endif

        // The canary must certify DSS before the target walk on both architectures.
        walkProbeResult = stackWalkGuard_->ScheduleDssProbe(canary.managedId) ? stackWalkGuard_->AwaitProbeResult()
                                                                              : ProbeResult::Failed;
        if (walkProbeResult != ProbeResult::Success)
            return E_ABORT;

#if defined(_M_AMD64)
        return nativeWalk_->ContinueFromProbedFrame0(target, managedThreadId, ctx, frame0, clientData);
#else
        return profilerApi_->DoStackSnapshotUnseeded(managedThreadId, clientData);
#endif
    };

    const auto settle = [&]() noexcept
    {
        const auto cleanup = SettleThreadHandles(state, *stackWalkGuard_, canaryHandle, &targetHandle);
        handlesAbandoned_ |= cleanup == CleanupResult::Failed;
        return cleanup;
    };
    try
    {
        hr = capture();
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
        trace::Logger::Debug("[NetFxRuntimeCapture] Probe abandoned. ManagedID=", managedThreadId,
                             ", OsID=", osThreadId, ", CanaryOsID=", canary.osId,
                             ", Reason=", StackWalkGuard::ProbeResultName(walkProbeResult));
        return E_ABORT;
    }
    return hr;
}

void NetFxRuntimeCapture::RequestShutdown() noexcept
{
    if (stackWalkGuard_ != nullptr)
        stackWalkGuard_->RequestShutdown();
}

bool NetFxRuntimeCapture::WaitForShutdown() noexcept
{
    return StackWalkGuard::WaitForShutdown(stackWalkGuard_);
}

// ---------------------------------------------------------------------------
// Canary bookkeeping
// ---------------------------------------------------------------------------

void NetFxRuntimeCapture::ReelectCanaryLocked()
{
    canary_ = {};
    for (const auto& [tid, name] : threadNames_)
    {
        if (!options_.IsCanaryThreadName(name))
        {
            continue;
        }
        auto it = activeThreads_.find(tid);
        if (it == activeThreads_.end())
        {
            continue;
        }
        canary_ = CanarySnapshot{tid, it->second};
        trace::Logger::Info("[NetFxRuntimeCapture] New canary elected. ManagedID=", tid, ", OsID=", it->second);
        return;
    }
}

void NetFxRuntimeCapture::OnThreadDestroyed(ThreadID threadId)
{
    std::lock_guard<std::mutex> lock(mutex_);

    activeThreads_.erase(threadId);
    threadNames_.erase(threadId);

    if (canary_.managedId != threadId)
    {
        return;
    }

    trace::Logger::Info("[NetFxRuntimeCapture] Canary destroyed. ManagedID=", threadId);
    ReelectCanaryLocked();
}

void NetFxRuntimeCapture::OnThreadNameChanged(ThreadID threadId, ULONG cchName, WCHAR name[])
{
    if (name == nullptr || cchName == 0)
    {
        return;
    }

    std::wstring                threadName(name, cchName);
    std::lock_guard<std::mutex> lock(mutex_);

    threadNames_[threadId] = threadName;

    if (canary_.IsValid() || !options_.IsCanaryThreadName(threadName))
    {
        return;
    }

    auto it = activeThreads_.find(threadId);
    if (it == activeThreads_.end())
    {
        return;
    }

    canary_ = CanarySnapshot{threadId, it->second};
    trace::Logger::Info("[NetFxRuntimeCapture] Canary designated via NameChanged. ManagedID=", threadId,
                        ", OsID=", it->second, ", Name=", threadName);
}

void NetFxRuntimeCapture::OnThreadAssignedToOSThread(ThreadID managedThreadId, DWORD osThreadId)
{
    std::lock_guard<std::mutex> lock(mutex_);

    activeThreads_[managedThreadId] = osThreadId;

    if (canary_.IsValid())
    {
        return;
    }

    auto nameIt = threadNames_.find(managedThreadId);
    if (nameIt == threadNames_.end() || !options_.IsCanaryThreadName(nameIt->second))
    {
        return;
    }

    canary_ = CanarySnapshot{managedThreadId, osThreadId};
    trace::Logger::Info("[NetFxRuntimeCapture] Canary designated via AssignedToOSThread. ManagedID=", managedThreadId,
                        ", OsID=", osThreadId);
}

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
