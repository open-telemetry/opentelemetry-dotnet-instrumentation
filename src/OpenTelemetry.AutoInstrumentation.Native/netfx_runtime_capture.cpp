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
    , stackWalkGuard_(std::make_unique<StackWalkGuard>(profilerApi, options.probeTimeout, options.threadOperations))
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

NetFxRuntimeCapture::~NetFxRuntimeCapture()
{
    RequestShutdown();
    WaitForShutdown();
}

bool NetFxRuntimeCapture::CanStartCapture() const noexcept
{
    return stackWalkGuard_ != nullptr && stackWalkGuard_->IsIdle();
}

HRESULT NetFxRuntimeCapture::SuspendRuntime()
{
    // NetFx leaves the runtime running, so the worker can close handles
    // after both thread guards unwind and before the next request starts.
    return stackWalkGuard_->BeginCohort(/*closeBetweenRequests=*/true) ? S_OK : E_FAIL;
}

void NetFxRuntimeCapture::ResumeRuntime() noexcept
{
    stackWalkGuard_->EndCohort();
}

bool NetFxRuntimeCapture::WaitForCaptureReady() noexcept
{
    return stackWalkGuard_ != nullptr && stackWalkGuard_->WaitForCaptureReady();
}

void NetFxRuntimeCapture::ReportPendingDiagnostic() noexcept
{
    if (stackWalkGuard_ != nullptr)
        stackWalkGuard_->ReportPendingDiagnostic();
}

bool NetFxRuntimeCapture::IsTerminallyFaulted() const noexcept
{
    return stackWalkGuard_ != nullptr && stackWalkGuard_->HasFailed();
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

    const auto deadline   = clientData->deadline;
    DWORD      osThreadId = 0;
    const auto expired    = [deadline] { return std::chrono::steady_clock::now() >= deadline; };
    const auto endCohort  = [&]() -> HRESULT
    {
        stackWalkGuard_->SetDiagnosticThread(managedThreadId, osThreadId, canary.osId);
        clientData->endCohortRequested = true;
        return S_FALSE;
    };
    RequestGuard request(*stackWalkGuard_, /*includeCanary=*/true, deadline);
    if (!request)
        return endCohort();

    HRESULT hr = profilerApi_->GetThreadInfo(managedThreadId, &osThreadId);
    if (FAILED(hr) || osThreadId == 0)
    {
        trace::Logger::Debug("[NetFxRuntimeCapture] GetThreadInfo failed. ManagedID=", managedThreadId,
                             ", HRESULT=", trace::HResultStr(hr));
        return FAILED(hr) ? hr : E_FAIL;
    }
    if (expired())
        return endCohort();

    HANDLE targetHandle = nullptr;
    HANDLE canaryHandle = nullptr;
    if (const auto status = request.Open(osThreadId, targetHandle); status != S_OK)
    {
        stackWalkGuard_->RecordThreadFailure(status, managedThreadId, osThreadId, canary.osId);
        return status;
    }
    if (expired())
        return endCohort();
    if (const auto status = request.Open(canary.osId, canaryHandle, true); status != S_OK)
    {
        stackWalkGuard_->RecordThreadFailure(status, managedThreadId, osThreadId, canary.osId);
        return status;
    }
    if (expired())
        return endCohort();

    ThreadSuspensionGuard target(targetHandle, options_.threadOperations, request.SuspensionState());
    if (!target)
    {
        stackWalkGuard_->RecordThreadFailure(target.Status(), managedThreadId, osThreadId, canary.osId);
        return target.Status();
    }
    if (expired())
        return endCohort();
    ThreadSuspensionGuard canaryGuard(canaryHandle, options_.threadOperations, request.SuspensionState());
    if (!canaryGuard)
    {
        stackWalkGuard_->RecordThreadFailure(canaryGuard.Status(), managedThreadId, osThreadId, canary.osId);
        return canaryGuard.Status();
    }

    using ProbeResult = StackWalkGuard::ProbeResult;
    CONTEXT ctx{};
    if (!stackWalkGuard_->PostThreadPreparation(request.BorrowHandles(), ctx, deadline))
        return endCohort();
    const auto prepared = stackWalkGuard_->AwaitProbeResult(deadline);
    if (prepared == ProbeResult::ThreadExited)
        return S_FALSE;
    if (prepared != ProbeResult::Success)
        return endCohort();

#if defined(_M_AMD64)
    continuous_profiler::CapturedFrame frame0{};
    if (!stackWalkGuard_->PostRtlFrame0Probe(ctx, frame0, deadline) ||
        stackWalkGuard_->AwaitProbeResult(deadline) != ProbeResult::Success)
        return endCohort();
#endif

    // Certify DSS on the canary before walking the target.
    if (!stackWalkGuard_->PostDssProbe(canary.managedId, deadline) ||
        stackWalkGuard_->AwaitProbeResult(deadline) != ProbeResult::Success)
        return endCohort();

#if defined(_M_AMD64)
    return nativeWalk_->ContinueFromProbedFrame0(target, managedThreadId, ctx, frame0, clientData);
#else
    return profilerApi_->DoStackSnapshotUnseeded(managedThreadId, clientData);
#endif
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
