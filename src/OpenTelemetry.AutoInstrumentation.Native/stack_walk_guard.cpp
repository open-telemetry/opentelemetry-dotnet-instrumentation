// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#include "stack_walk_guard.h"

#if defined(_WIN32)

#if defined(_M_AMD64)
// Only the RTL frame-0 path consults the symbol-resolver cache; gate
// the include to keep x86 builds free of the resolver's x64-only TU.
#include "native_symbol_resolver_impl.h"
#endif
#include "string_utils.h"
#include "logger.h"

#include <vector>
#include <algorithm>

namespace ProfilerStackCapture
{

namespace
{
bool ShouldProbeCloseHandle(const ThreadOperations& operations) noexcept
{
    if (operations.getModuleHandle(WStr("picohelper.dll")) == nullptr)
        return false;

    // App Service establishes sandbox/package mode at process startup. Cache it
    // before starting the worker; changes to deployment settings require restart.
    // Match Pico's first-nonempty setting precedence, including legacy names.
    for (const auto* name : {WStr("WEBSITE_USE_ZIP"), WStr("WEBSITE_RUN_FROM_ZIP"), WStr("WEBSITE_RUN_FROM_PACKAGE")})
    {
        WCHAR       value[2]{};
        const DWORD length = operations.getEnvironmentVariable(name, value, 2);
        if (length != 0)
        {
            // Values may be package URLs. Only an exact "0" disables the mode;
            // a value larger than this buffer is necessarily nonzero.
            return length != 1 || value[0] != '0';
        }
    }
    return false;
}
} // namespace

const char* StackWalkGuard::ProbeResultName(ProbeResult result) noexcept
{
    switch (result)
    {
        case ProbeResult::Success:
            return "Success";
        case ProbeResult::Failed:
            return "Failed";
        case ProbeResult::Stopping:
            return "Stopping";
        case ProbeResult::ThreadExited:
            return "ThreadExited";
        case ProbeResult::HeapOrStlLockTimeout:
            return "HeapOrStlLockTimeout";
        case ProbeResult::ContextTimeout:
            return "ContextTimeout";
        case ProbeResult::CloseHandleProbeTimeout:
            return "CloseHandleProbeTimeout";
        case ProbeResult::CanaryDssTimeout:
            return "CanaryDssTimeout";
#if defined(_M_AMD64)
        case ProbeResult::RtlLookupTimeout:
            return "RtlLookupTimeout";
        case ProbeResult::ClrIpMapTimeout:
            return "ClrIpMapTimeout";
        case ProbeResult::LoaderLockTimeout:
            return "LoaderLockTimeout";
        case ProbeResult::RtlUnwindTimeout:
            return "RtlUnwindTimeout";
#endif
        default:
            return "Unknown";
    }
}

const char* StackWalkGuard::DiagnosticReasonName(DiagnosticReason reason) noexcept
{
    switch (reason)
    {
        case DiagnosticReason::ProbeFailure:
            return "ProbeFailure";
        case DiagnosticReason::ThreadAcquisitionFailed:
            return "ThreadAcquisitionFailed";
        case DiagnosticReason::HandleCloseFailed:
            return "HandleCloseFailed";
        case DiagnosticReason::WorkerInitializationFailed:
            return "WorkerInitializationFailed";
        case DiagnosticReason::WorkerException:
            return "WorkerException";
        case DiagnosticReason::ThreadResumeFailed:
            return "ThreadResumeFailed";
        case DiagnosticReason::RuntimeResumeFailed:
            return "RuntimeResumeFailed";
        default:
            return "None";
    }
}

void StackWalkGuard::RecordDiagnosticLocked(DiagnosticReason reason, HRESULT status, ProbeResult probe) noexcept
{
    if (diagnostic_.reason != DiagnosticReason::None && diagnostic_.reason != DiagnosticReason::ProbeFailure &&
        diagnostic_.reason != DiagnosticReason::ThreadAcquisitionFailed)
        return;
    // A successful late return never clears this independent failure record.
    diagnostic_ = {reason, probe, status};
}

void StackWalkGuard::SetDiagnosticThread(ThreadID managedThreadId, DWORD osThreadId, DWORD canaryOsThreadId) noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (diagnostic_.reason == DiagnosticReason::ProbeFailure)
    {
        diagnostic_.managedThreadId  = managedThreadId;
        diagnostic_.osThreadId       = osThreadId;
        diagnostic_.canaryOsThreadId = canaryOsThreadId;
    }
}

bool StackWalkGuard::TryTakeDiagnostic(Diagnostic& diagnostic) noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    // EndCohort follows runtime release; EndRequest follows thread release.
    // A failed release stays sticky even after either scope has unwound.
    if (cohortActive_ || reservedCloseSlots_ != 0 || resumeUnconfirmed_ || diagnostic_.reason == DiagnosticReason::None)
        return false;
    diagnostic  = diagnostic_;
    diagnostic_ = {};
    return true;
}

void StackWalkGuard::RecordThreadFailure(HRESULT  status,
                                         ThreadID managedThreadId,
                                         DWORD    osThreadId,
                                         DWORD    canaryOsThreadId) noexcept
{
    // S_FALSE denotes an exited thread, which is an expected quiet skip.
    if (!FAILED(status))
        return;
    std::lock_guard<std::mutex> lock(mutex_);
    RecordDiagnosticLocked(DiagnosticReason::ThreadAcquisitionFailed, status);
    if (diagnostic_.reason == DiagnosticReason::ThreadAcquisitionFailed)
    {
        diagnostic_.managedThreadId  = managedThreadId;
        diagnostic_.osThreadId       = osThreadId;
        diagnostic_.canaryOsThreadId = canaryOsThreadId;
    }
}

void StackWalkGuard::ReportPendingDiagnostic() noexcept
{
    Diagnostic diagnostic;
    if (!TryTakeDiagnostic(diagnostic))
        return;
    // No worker mutex is held while formatting or entering the logger.
    try
    {
        if (diagnostic.reason == DiagnosticReason::ProbeFailure)
            trace::Logger::Debug("[StackCapture] Probe abandoned. ManagedID=", diagnostic.managedThreadId,
                                 ", OsID=", diagnostic.osThreadId, ", CanaryOsID=", diagnostic.canaryOsThreadId,
                                 ", Reason=", ProbeResultName(diagnostic.probe));
        else if (diagnostic.reason == DiagnosticReason::ThreadAcquisitionFailed)
            trace::Logger::Debug("[StackCapture] Thread acquisition failed. ManagedID=", diagnostic.managedThreadId,
                                 ", OsID=", diagnostic.osThreadId, ", CanaryOsID=", diagnostic.canaryOsThreadId,
                                 ", HRESULT=", trace::HResultStr(diagnostic.status));
        else
            trace::Logger::Error("[StackCapture] Capture worker stopped. Reason=",
                                 DiagnosticReasonName(diagnostic.reason),
                                 ", HRESULT=", trace::HResultStr(diagnostic.status));
    }
    catch (...)
    {
        // Diagnostics must never escape into the host application.
    }
}

StackWalkGuard::ProbeResult StackWalkGuard::TimeoutResultForStage(ProbeStage stage) noexcept
{
    switch (stage)
    {
        case ProbeStage::HeapOrStlGate:
            return ProbeResult::HeapOrStlLockTimeout;
        case ProbeStage::ThreadContext:
            return ProbeResult::ContextTimeout;
        case ProbeStage::CloseHandle:
            return ProbeResult::CloseHandleProbeTimeout;
        case ProbeStage::CanaryDss:
            return ProbeResult::CanaryDssTimeout;
#if defined(_M_AMD64)
        case ProbeStage::RtlLookup:
            return ProbeResult::RtlLookupTimeout;
        case ProbeStage::ClrIpMap:
            return ProbeResult::ClrIpMapTimeout;
        case ProbeStage::LoaderLock:
            return ProbeResult::LoaderLockTimeout;
        case ProbeStage::RtlUnwind:
            return ProbeResult::RtlUnwindTimeout;
#endif
        case ProbeStage::None:
        default:
            return ProbeResult::Failed;
    }
}

StackWalkGuard::StackWalkGuard(IProfilerApi*             profilerApi,
                               std::chrono::milliseconds probe_timeout,
                               ThreadOperations          threadOperations)
    : api_(profilerApi)
    , probe_timeout_(probe_timeout)
    , threadOperations_(threadOperations)
    , closeHandleProbeEnabled_(ShouldProbeCloseHandle(threadOperations_))
{
    // A native thread entry point must not allow a C++ exception to escape: std::thread
    // converts that into std::terminate. WorkerLoop owns that boundary and publishes
    // a terminal failure if its core loop throws.
    worker_ = std::make_unique<std::thread>([this]() noexcept { WorkerLoop(); });
    // Acquire the reference before any probe can get stuck inside a hook.
    // The timeout path keeps the guard and this reference for process lifetime.
    static const int moduleAnchor = 0;
    ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&moduleAnchor),
                         &moduleReference_);
}

StackWalkGuard::~StackWalkGuard()
{
    RequestShutdown();
    WaitForShutdown();
    if (moduleReference_ != nullptr)
        ::FreeLibrary(moduleReference_);
}

void StackWalkGuard::WaitForShutdown() noexcept
{
    if (worker_ && worker_->joinable())
        worker_->join();
    worker_.reset();
}

bool StackWalkGuard::WaitForShutdown(std::unique_ptr<StackWalkGuard>& guard, DWORD closeHandleTimeoutMs) noexcept
{
    if (guard == nullptr)
        return true;

    if (guard->moduleReference_ != nullptr && guard->worker_ && guard->worker_->joinable() &&
        ::WaitForSingleObject(guard->worker_->native_handle(), closeHandleTimeoutMs) == WAIT_TIMEOUT)
    {
        std::lock_guard<std::mutex> lock(guard->mutex_);
        const auto                  stage = guard->GetStage();
        // On x64, RTL lookup can call a CLR-owned dynamic function table callback.
        const bool canUseClr = stage == ProbeStage::None || stage == ProbeStage::CanaryDss
#if defined(_M_AMD64)
                               || stage == ProbeStage::RtlLookup || stage == ProbeStage::ClrIpMap
#endif
            ;
        if (guard->state_ == State::Stopping && !canUseClr)
        {
            // This stage cannot enter the CLR. Stopping rejects every later
            // stage, so the worker may finish without the borrowed profiler API.
            // Do not destroy its state or close its thread handle here.
            guard->api_ = nullptr;
            (void)guard.release();
            return false;
        }
    }

    {
        std::unique_lock<std::mutex> lock(guard->mutex_);
        if (guard->resumeUnconfirmed_)
        {
            // MSVC join and detach both close the native handle. A suspended
            // fence owner may still block that close, even after worker exit.
            guard->cv_.wait(lock, [&guard] { return guard->workerFinished_ || !guard->worker_; });
            guard->api_ = nullptr;
            (void)guard.release();
            return false;
        }
    }

    guard->WaitForShutdown();
    return true;
}

void StackWalkGuard::RequestShutdown() noexcept
{
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (state_ == State::Stopping)
        {
            return;
        }

        abandon_ = true;
        state_   = State::Stopping;
    }
    cv_.notify_all();
}

void StackWalkGuard::StopAfterResumeFailure(HRESULT status) noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    RecordDiagnosticLocked(DiagnosticReason::RuntimeResumeFailed, status);
    StopAfterResumeFailureLocked();
}

void StackWalkGuard::StopAfterResumeFailureLocked() noexcept
{
    RecordDiagnosticLocked(DiagnosticReason::ThreadResumeFailed);
    resumeUnconfirmed_ = true;
    abandon_           = true;
    failed_            = true;
    state_             = State::Stopping;
    cv_.notify_all();
}

bool StackWalkGuard::WaitForInitialization() noexcept
{
    try
    {
        std::unique_lock<std::mutex> lk(mutex_);
        cv_.wait(lk, [this] { return state_ != State::Starting; });
        return state_ == State::Idle;
    }
    catch (...)
    {
        return false;
    }
}

bool StackWalkGuard::IsIdle() const noexcept
{
    std::lock_guard<std::mutex> lk(mutex_);
    return IsIdleLocked();
}

bool StackWalkGuard::IsIdleLocked() const noexcept
{
    return CanPostLocked() && !cohortActive_ && pendingCloseCount_ == 0;
}

bool StackWalkGuard::CanPostLocked() const noexcept
{
    return state_ == State::Idle && !failed_ && (pendingCloseCount_ == 0 || (cohortActive_ && !closeBetweenRequests_));
}

bool StackWalkGuard::IsProbeActive() const noexcept
{
    return !abandon_ && std::chrono::steady_clock::now() < req_.deadline;
}

bool StackWalkGuard::CanClosePendingHandleLocked() const noexcept
{
    return state_ == State::Idle && pendingCloseCount_ != 0 && reservedCloseSlots_ == 0 &&
           (!cohortActive_ || closeBetweenRequests_);
}

bool StackWalkGuard::StartNativeStage(ProbeStage stage) noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != State::Running || !IsProbeActive())
        return false;
    SetStage(stage);
    return true;
}

bool StackWalkGuard::WaitForCaptureReady() noexcept
{
    try
    {
        std::unique_lock<std::mutex> lk(mutex_);
        cv_.wait(lk, [this] { return IsIdleLocked() || state_ == State::Stopping; });
        return IsIdleLocked();
    }
    catch (...)
    {
        return false;
    }
}

bool StackWalkGuard::PostProbe(const ProbeRequest& req, CaptureDeadline deadline)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (!CanPostLocked() || std::chrono::steady_clock::now() >= deadline)
    {
        return false;
    }

    // Latch the request by value under mutex_. ProbeRequest is a
    // trivially-copyable POD (scalars + borrowed pointers + two embedded
    // structs on x64); no allocation happens on this (suspending) thread.
    req_          = req;
    req_.deadline = deadline;
    abandon_      = false;
    result_       = ProbeResult::Failed;
    // Reset the stage breadcrumb so a stale stage from a previous abandoned
    // round cannot leak into the next timeout classification.
    SetStage(ProbeStage::None);
    state_ = State::Scheduled;
    cv_.notify_all();
    return true;
}

bool StackWalkGuard::PostDssProbe(ThreadID canary, CaptureDeadline deadline)
{
    ProbeRequest req;
    req.kind   = ProbeKind::CanaryDss;
    req.canary = canary;
    return PostProbe(req, deadline);
}

bool StackWalkGuard::PostCloseHandleProbe(CaptureDeadline deadline)
{
    ProbeRequest req;
    req.kind = ProbeKind::CloseHandle;
    return PostProbe(req, deadline);
}

bool StackWalkGuard::BeginCohort(bool closeBetweenRequests) noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!IsIdleLocked())
        return false;
    closeBetweenRequests_ = closeBetweenRequests;
    cohortActive_         = true;
    return true;
}

void StackWalkGuard::EndCohort() noexcept
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cohortActive_ = false;
    }
    cv_.notify_all();
}

bool StackWalkGuard::BeginRequest(bool includeCanary, CaptureDeadline deadline)
{
    std::unique_lock<std::mutex> lock(mutex_);
    if (closeBetweenRequests_ && pendingCloseCount_ != 0)
    {
        // The previous request resumed both threads before queuing cleanup.
        // Keep them runnable until the worker finishes closing both handles.
        cv_.wait_until(lock, deadline,
                       [this] { return pendingCloseCount_ == 0 || state_ == State::Stopping || !cohortActive_; });
    }

    const size_t handles = includeCanary ? 2 : 1;
    if (!cohortActive_ || !CanPostLocked() || reservedCloseSlots_ != 0 ||
        std::chrono::steady_clock::now() >= deadline || pendingCloseCount_ + handles > pendingCloses_.size())
        return false;
    reservedCloseSlots_ = handles;
    return true;
}

HRESULT StackWalkGuard::OpenRequestThread(DWORD osThreadId, HANDLE& handle, bool canary)
{
    if (handle != nullptr || reservedCloseSlots_ == 0 || (canary && reservedCloseSlots_ != 2))
        return E_FAIL;

    const HANDLE opened =
        threadOperations_.open(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME | SYNCHRONIZE, FALSE, osThreadId);
    if (!IsValidThreadHandle(opened))
    {
        const auto error = threadOperations_.getLastError();
        return error == ERROR_INVALID_PARAMETER || error == ERROR_NOT_FOUND ? S_FALSE : E_FAIL;
    }
    handle = opened;
    return S_OK;
}

bool StackWalkGuard::PostThreadPreparation(ThreadCaptureHandles borrowed, CONTEXT& context, CaptureDeadline deadline)
{
    if (reservedCloseSlots_ == 0 || !IsValidThreadHandle(borrowed.target) ||
        (reservedCloseSlots_ == 2 ? !IsValidThreadHandle(borrowed.canary) : borrowed.canary != nullptr))
        return false;

    ProbeRequest req;
    req.kind         = ProbeKind::PrepareThreads;
    req.target       = borrowed.target;
    req.canaryHandle = borrowed.canary;
    req.ctx_inout    = &context;
    return PostProbe(req, deadline);
}

void StackWalkGuard::EndRequest(ThreadCaptureHandles released) noexcept
{
    bool deferClose;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // A timed-out probe can still borrow the handles. A stopped worker
        // may also have in-flight work, so leave its handles for teardown.
        deferClose = closeHandleProbeEnabled_ || state_ != State::Idle;
        if (deferClose)
        {
            if (state_ == State::Scheduled || state_ == State::Running)
                abandon_ = true;
            // The worker drains in reverse order, so stage the canary last.
            if (released.target != nullptr)
                pendingCloses_[pendingCloseCount_++] = released.target;
            if (released.canary != nullptr)
                pendingCloses_[pendingCloseCount_++] = released.canary;
        }
        reservedCloseSlots_ = 0;
    }
    if (deferClose)
    {
        cv_.notify_all();
        return;
    }

    // Both thread guards have already resumed their threads. When CloseHandle
    // probing is disabled, completed requests can close before the next target.
    for (const auto handle : {released.canary, released.target})
    {
        if (handle == nullptr)
            continue;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (state_ == State::Stopping)
                return;
        }
        if (threadOperations_.close == nullptr || threadOperations_.close(handle) == FALSE)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            RecordDiagnosticLocked(DiagnosticReason::HandleCloseFailed);
            failed_ = true;
            state_  = State::Stopping;
            cv_.notify_all();
            return;
        }
    }
}

void StackWalkGuard::AbortRequestAfterResumeFailure() noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    // The sampler leaves the unconfirmed request's handles open for process teardown.
    reservedCloseSlots_ = 0;
    StopAfterResumeFailureLocked();
}

bool StackWalkGuard::HasFailed() const noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    return failed_;
}

#if defined(_M_AMD64)
bool StackWalkGuard::PostRtlFrame0Probe(CONTEXT&                            ctx,
                                        continuous_profiler::CapturedFrame& frame,
                                        CaptureDeadline                     deadline)
{
    ProbeRequest req;
    req.kind      = ProbeKind::RtlFrame0;
    req.ctx_inout = &ctx;
    req.frame_out = &frame;
    // Snapshot input before handing the request to the worker. Await may return
    // early on timeout or shutdown, so the worker must never read caller-owned
    // storage after posting. The pointers remain commit-only outputs.
    req.staged_ctx = ctx;
    return PostProbe(req, deadline);
}
#endif // defined(_M_AMD64)

StackWalkGuard::ProbeResult StackWalkGuard::AwaitProbeResult(CaptureDeadline deadline)
{
    std::unique_lock<std::mutex> lk(mutex_);
    deadline = (std::min)({deadline, req_.deadline, std::chrono::steady_clock::now() + probe_timeout_});
    bool done;
    try
    {
        done = cv_.wait_until(lk, deadline, [this] { return state_ == State::Idle || state_ == State::Stopping; });
    }
    catch (...)
    {
        abandon_ = true;
        throw;
    }

    if (state_ == State::Stopping)
    {
        abandon_ = true;
        return ProbeResult::Stopping;
    }

    if (!done || std::chrono::steady_clock::now() >= deadline)
    {
        // Timeout. Derive a precise result from the worker's last
        // published probe stage, then set the abandon flag so the worker
        // discards staged outputs when it eventually unblocks.
        abandon_ = true;
        result_  = TimeoutResultForStage(GetStage());
        RecordDiagnosticLocked(DiagnosticReason::ProbeFailure, E_FAIL, result_);
        return result_;
    }

    if (result_ == ProbeResult::Success && req_.ctx_inout != nullptr)
    {
        *req_.ctx_inout = req_.staged_ctx;
#if defined(_M_AMD64)
        if (req_.frame_out != nullptr)
            *req_.frame_out = req_.staged_frame;
#endif
    }
    if (result_ != ProbeResult::Success && result_ != ProbeResult::ThreadExited)
        RecordDiagnosticLocked(DiagnosticReason::ProbeFailure, E_FAIL, result_);
    return result_;
}

void StackWalkGuard::WorkerLoop() noexcept
{
    bool failed = false;
    try
    {
        WorkerLoopCore();
    }
    catch (...)
    {
        failed = true;
    }

    try
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (failed)
        {
            RecordDiagnosticLocked(DiagnosticReason::WorkerException);
            result_ = ProbeResult::Failed;
            failed_ = true;
            state_  = State::Stopping;
            SetStage(ProbeStage::None);
        }
        workerFinished_ = true;
        cv_.notify_all();
    }
    catch (...)
    {
    }
}

void StackWalkGuard::WorkerLoopCore()
{
    HRESULT initializeResult = E_INVALIDARG;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (state_ == State::Stopping)
        {
            return;
        }
    }

    if (api_ != nullptr)
    {
        try
        {
            initializeResult = api_->InitializeCurrentThread();
        }
        catch (...)
        {
            initializeResult = E_FAIL;
        }
    }

    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (state_ == State::Stopping)
        {
            return;
        }

        if (FAILED(initializeResult))
        {
            RecordDiagnosticLocked(DiagnosticReason::WorkerInitializationFailed, initializeResult);
            result_ = ProbeResult::Failed;
            state_  = State::Stopping;
        }
        else
        {
            state_ = State::Idle;
        }
    }
    cv_.notify_all();

    if (SUCCEEDED(initializeResult))
        ProcessRequests();
}

void StackWalkGuard::ProcessRequests()
{
    for (;;)
    {
        ProbeRequest req;
        HANDLE       handle = nullptr;
        switch (WaitAndClaimWork(req, handle))
        {
            case WorkKind::Quit:
                return;
            case WorkKind::Probe:
            {
                const bool ok = RunProbe(req);
                CompleteProbe(req, ok);
                break;
            }
            case WorkKind::CloseHandle:
                ClosePendingHandle(handle);
                break;
        }
    }
}

StackWalkGuard::WorkKind StackWalkGuard::WaitAndClaimWork(ProbeRequest& req, HANDLE& handle)
{
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;)
    {
        cv_.wait(lock, [this]
                 { return state_ == State::Stopping || state_ == State::Scheduled || CanClosePendingHandleLocked(); });

        // Check terminal stop before every claim, including between two closes.
        if (state_ == State::Stopping)
            return WorkKind::Quit;

        if (state_ == State::Scheduled)
        {
            if (!IsProbeActive())
            {
                state_ = State::Idle;
                cv_.notify_all();
                continue;
            }
            req    = req_;
            state_ = State::Running;
            return WorkKind::Probe;
        }

        handle = pendingCloses_[pendingCloseCount_ - 1];
        state_ = State::Running;
        SetStage(ProbeStage::CloseHandle);
        return WorkKind::CloseHandle;
    }
}

void StackWalkGuard::CompleteProbe(const ProbeRequest& req, bool ok)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        SetStage(ProbeStage::None);
        if (state_ == State::Stopping)
            return;

        // Only the sampler copies these staged outputs to its own storage.
        if (IsProbeActive())
        {
            result_ = ok ? ProbeResult::Success : req.failure;
            if (ok && req.ctx_inout != nullptr)
            {
                req_.staged_ctx = req.staged_ctx;
#if defined(_M_AMD64)
                req_.staged_frame = req.staged_frame;
#endif
            }
        }
        state_ = State::Idle;
    }
    cv_.notify_all();
}

void StackWalkGuard::ClosePendingHandle(HANDLE handle)
{
    const bool closed = threadOperations_.close != nullptr && threadOperations_.close(handle) != FALSE;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (closed)
        {
            pendingCloses_[--pendingCloseCount_] = nullptr;
            if (state_ != State::Stopping)
                state_ = State::Idle;
        }
        else
        {
            RecordDiagnosticLocked(DiagnosticReason::HandleCloseFailed);
            failed_ = true;
            state_  = State::Stopping;
        }
        SetStage(ProbeStage::None);
    }
    cv_.notify_all();
}

bool StackWalkGuard::RunHeapOrStlGate()
{
    if (!StartNativeStage(ProbeStage::HeapOrStlGate))
        return false;

    // Exercise heap and STL locks outside the SEH-protected RTL function.
    std::vector<int> values{1, 2, 3};
    return true;
}

bool StackWalkGuard::RunProbe(ProbeRequest& req)
{
    try
    {
        switch (req.kind)
        {
            case ProbeKind::CloseHandle:
                return RunCloseHandleChecks();
            case ProbeKind::PrepareThreads:
                return RunThreadPreparation(req);
            case ProbeKind::CanaryDss:
                return RunHeapOrStlGate() && RunCanaryChecks(req.canary);
#if defined(_M_AMD64)
            case ProbeKind::RtlFrame0:
                return RunHeapOrStlGate() && RunRtlFrame0Checks(req);
#endif
            case ProbeKind::None:
                return false;
        }
    }
    catch (...)
    {
        // Allocation or probe failure uses the same verdict path as a failed call.
        return false;
    }
    return false;
}

bool StackWalkGuard::RunCloseHandleChecks()
{
    if (threadOperations_.open == nullptr || threadOperations_.close == nullptr ||
        !StartNativeStage(ProbeStage::CloseHandle))
    {
        return false;
    }

    // Use a disposable handle owned by this worker. If the hook's fence is
    // held by a suspended thread, this call blocks here; the caller times out,
    // resumes the suspended thread, and the worker can then finish safely.
    HANDLE probeHandle = threadOperations_.open(THREAD_QUERY_INFORMATION, FALSE, ::GetCurrentThreadId());
    if (!IsValidThreadHandle(probeHandle))
    {
        return false;
    }

    // Even when the sampler has abandoned the probe, the worker owns the scratch handle.
    const BOOL closed = threadOperations_.close(probeHandle);
    if (closed != FALSE)
        return true;

    // The handle may still be open. Stop admission to avoid accumulating
    // disposable handles on subsequent probes.
    {
        std::lock_guard<std::mutex> lock(mutex_);
        RecordDiagnosticLocked(DiagnosticReason::HandleCloseFailed);
        failed_ = true;
        state_  = State::Stopping;
        SetStage(ProbeStage::None);
    }
    cv_.notify_all();
    return false;
}

bool StackWalkGuard::RunThreadPreparation(ProbeRequest& req)
{
    const auto readContext = [&](HANDLE handle, CONTEXT& context)
    {
        if (!StartNativeStage(ProbeStage::ThreadContext))
            return false;
        context.ContextFlags = CONTEXT_FULL;
        if (threadOperations_.getContext(handle, &context) != FALSE)
            return true;
        if (StartNativeStage(ProbeStage::ThreadContext) && threadOperations_.wait(handle, 0) == WAIT_OBJECT_0)
            req.failure = ProbeResult::ThreadExited;
        return false;
    };

    CONTEXT canaryContext{};
    if (!readContext(req.target, req.staged_ctx) ||
        (req.canaryHandle != nullptr && !readContext(req.canaryHandle, canaryContext)))
        return false;

#if defined(_M_AMD64)
    return !IsCloseHandleProbeEnabled() || RunCloseHandleChecks();
#else
    return true;
#endif
}

bool StackWalkGuard::RunCanaryChecks(ThreadID canary)
{
    // The heap/STL check has completed before dispatch.

    // Process-wide DSS health (optional). canary == 0 reduces to an
    // STL-only round (gate already done) - nothing further to verify.
    if (canary == 0)
        return true;
    if (!StartNativeStage(ProbeStage::CanaryDss))
        return false;

    StackSnapshotCallbackContext sink{};
    bool                         fired = false;
    sink.callback                      = [&fired](StackSnapshotCallbackContext*) -> HRESULT
    {
        fired = true;
        return S_FALSE;
    };

    const HRESULT hr = api_->DoStackSnapshotUnseeded(canary, &sink);
    return fired && hr == CORPROF_E_STACKSNAPSHOT_ABORTED;
}

#if defined(_M_AMD64)
// ---------------------------------------------------------------------------
// RTL Frame-0 Probe: Zero-Waste Safety Gate
// ---------------------------------------------------------------------------
//
// This probe is not a dry run. It is simultaneously a deadlock-safety proof
// and a productive computation. Upon success it commits two outputs:
//
//   staged_frame  - Fully composed frame-0 (classified IP, functionId,
//                   managed/native verdict). Ready to emit via callback.
//   staged_ctx    - CONTEXT unwound to frame-1. Ready to feed directly
//                   into WalkNativeUntilManaged as the continuation seed.
//
// A naive probe-then-redo pattern would execute each hazardous call twice:
//
//   Probe pass:  RtlLookup + GetFunctionFromIP + GetModuleFileNameW + Unwind
//   Work pass:   RtlLookup + GetFunctionFromIP + GetModuleFileNameW + Unwind
//
// This design collapses both into one pass. Each call serves dual purpose:
//
//   RtlLookupFunctionEntry  - proves target does not hold RTL CS
//                             AND yields the RUNTIME_FUNCTION for unwind.
//   GetFunctionFromIP       - proves target does not hold CLR JIT/IP-map CS
//                             AND classifies the frame as managed or native.
//   GetModuleFileNameW      - proves target does not hold loader lock
//                             AND provides the path for system classification.
//   RtlVirtualUnwind        - proves unwind metadata is not corrupted by a
//                             CS-held update AND advances ctx to frame-1.
//
// The continuation walk (frames 1..N) is safe by induction: the probe proved
// the target does not hold any of the above CSes, and the target remains
// suspended for the entire round - it cannot subsequently acquire any CS.
// Therefore calls to the same APIs on the caller thread for frames 1..N
// cannot deadlock against the target.
//
// Verdict durability: which proofs survive target resumption
// ----------------------------------------------------------
// The induction above holds WHILE the target stays suspended. The abandon
// path (orchestrator timeout -> the caller's ThreadSuspensionGuard RAII resumes the
// target) can break that premise mid-probe, so every verdict is classified
// by how it behaves once the target runs again:
//
//   DURABLE - remains valid after resumption, and in fact only gets SAFER.
//     The heap / STL critical-section acquirability certified by the
//     HeapOrStlGate is the canonical case: a lock that was acquirable while
//     its potential holder was frozen is only more available once that
//     holder can run and release it. We therefore certify it ONCE per round
//     (in WorkerLoop) and trust it for the whole round, abandon or not. It
//     is also why the std::wstring / cache-emplace allocation reached via
//     IsSystemModuleFromPath needs no SEH - it rides a durable verdict.
//
//   TEMPORAL - valid ONLY for the lifetime of the suspension. Loader-lock
//     non-ownership (proved by GetModuleFileNameW) and .pdata validity (the
//     rtFunc / RUNTIME_FUNCTION dereference) evaporate the instant the target
//     resumes: a running target can take the loader lock (DllMain,
//     LoadLibrary/FreeLibrary) or FreeLibrary the module, unmapping the very
//     .pdata rtFunc points into and the module memory GetModuleFileNameW
//     reads. Each temporal-verdict access is therefore (a) wrapped in its own
//     SEH so an abandon/resume mid-call faults cleanly, and (b) read once into
//     a scalar while still inside that SEH. That is why rtFunc->BeginAddress
//     is latched as rtFuncBegin under the Step-1 SEH and never re-dereferenced
//     outside it, and why IsSystemModuleFromPath classifies off the already
//     captured path instead of re-entering GetModuleFileNameW.
//
//   Validity window (the "handle to the blade"): the probe forges a grip on
//     the hazardous APIs - but the grip is HELD, not welded. It lasts exactly
//     as long as the suspension lasts, NOT merely for the single probe call. The
//     target is resumed only by the caller's suspension-guard destructor,
//     which runs AFTER the continuation walk (frames 1..N) completes. So on
//     the normal path the probe's one hazardous pass forges a safe grip the
//     caller keeps for the WHOLE walk: each hazardous API (the "blade") is
//     safe to call again for frames 1..N because the suspension that made the
//     verdict true is still in force - this is the same fact the Step-3a SEH
//     comment states locally ("the target cannot be resumed until the entire
//     walk completes"). ABANDON is the ONLY event that closes the window early
//     (timeout -> resume mid-probe); that is precisely why temporal accesses
//     still carry per-call SEH + read-once + abandon checkpoints the happy
//     path would not otherwise need.
//
// Rule of thumb: a durable verdict is trusted process-wide for the round; a
// temporal verdict is trusted only under SEH, read-once, between the abandon
// checkpoints.
//
// The staging area (ProbeRequest::staged_ctx / staged_frame) exists precisely
// because the probe produces real outputs that must survive the mutex-guarded
// commit step. The worker publication step commits staged outputs to caller memory
// under lock, only on success and only when not abandoned.
// ---------------------------------------------------------------------------
bool StackWalkGuard::RunRtlFrame0Checks(ProbeRequest& req)
{
    // Keep non-trivially destructible locals outside this SEH function (MSVC C2712).

    if (req.ctx_inout == nullptr || req.frame_out == nullptr)
        return false;

    const DWORD64 frame0Rip = req.staged_ctx.Rip;
    if (frame0Rip == 0)
        return false;

    // Step 1: RtlLookupFunctionEntry. May block on loader CS / RTL
    // function-table CS held by the suspended target. SEH-guarded
    // because corrupt .pdata or an out-of-range IP can fault.
    DWORD64              imageBase    = 0;
    UNWIND_HISTORY_TABLE historyTable = {};
    PRUNTIME_FUNCTION    rtFunc       = nullptr;
    // Cache BeginAddress under THIS SEH, immediately after the lookup. The
    // RUNTIME_FUNCTION lives in the module's .pdata - module-resident memory
    // that an abandon/resume could unmap (a TEMPORAL verdict; see the
    // durability note above). Reading the field here (smallest
    // window, already inside SEH) means the later frameIp math uses a plain
    // scalar and never re-dereferences rtFunc outside SEH. rtFunc itself is
    // still handed to RtlVirtualUnwind in Step 4, but that read is covered by
    // Step 4's own __try.
    DWORD rtFuncBegin = 0;
    if (!StartNativeStage(ProbeStage::RtlLookup))
        return false;
    __try
    {
        rtFunc = RtlLookupFunctionEntry(frame0Rip, &imageBase, &historyTable);
        if (rtFunc != nullptr)
            rtFuncBegin = rtFunc->BeginAddress;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }

    // Step 2: Classify frame-0 as managed vs native via the CLR's IP
    // map. May acquire a CLR-internal CS.
    FunctionID managedFuncId = 0;
    HRESULT    fnHr          = E_FAIL;
    if (!StartNativeStage(ProbeStage::ClrIpMap))
        return false;
    __try
    {
        fnHr = api_->GetFunctionFromIP(reinterpret_cast<LPCBYTE>(frame0Rip), &managedFuncId);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }

    const bool isManaged = SUCCEEDED(fnHr) && managedFuncId != 0;

    // Step 3: Stage the decoded frame.
    req.staged_frame.frameInfo          = 0;
    req.staged_frame.contextSize        = 0;
    req.staged_frame.context            = nullptr;
    req.staged_frame.instructionPointer = static_cast<UINT_PTR>(frame0Rip);

    if (isManaged)
    {
        // Managed seed boundary. staged_ctx IS the seed - no unwind.
        // Caller will hand it to seeded DoStackSnapshot.
        req.staged_frame.functionId       = managedFuncId;
        req.staged_frame.isUnmanagedFrame = false;
    }
    else
    {
        // Native frame-0. Emit IP, then unwind staged_ctx in place so
        // the caller's fast-path RTL walk resumes from frame-1.
        req.staged_frame.functionId       = 0;
        req.staged_frame.isUnmanagedFrame = true;

        // Step 3a: Loader-lock probe + IsSystem classification.
        // GetModuleFileNameW acquires the loader lock - the SINGLE most
        // hazardous CS in the process (held by every DllMain, every
        // LoadLibrary/FreeLibrary, every loader walk). Worker bears it
        // under SEH (in case imageBase points to a partially-unloaded
        // module) and with imageBase != 0 precondition (NULL HMODULE
        // would return the EXE path - wrong classification).
        UINT_PTR frameIp        = static_cast<UINT_PTR>(req.staged_ctx.Rip);
        bool     classified     = false;
        bool     isSystemModule = false;
        if (imageBase != 0)
        {
            WCHAR modulePath[MAX_PATH] = {};
            DWORD pathLen              = 0;
            if (!StartNativeStage(ProbeStage::LoaderLock))
                return false;
            __try
            {
                // The SEH around GetModuleFileNameW in RunRtlFrame0Checks defends against
                //  orchestrator-timeout-induced RAII resume while the probe is blocked.
                //  The continuation path has no such hazard because the target cannot be resumed until
                //  the entire walk completes.
                pathLen = GetModuleFileNameW(reinterpret_cast<HMODULE>(imageBase), modulePath, MAX_PATH);
                // GetModuleFileNameW may not NUL-terminate when the path
                // fills or exceeds the buffer. Unconditionally force a
                // terminator.
                modulePath[MAX_PATH - 1] = WStr('\0');
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                pathLen = 0;
            }

            if (pathLen != 0)
            {
                if (!StartNativeStage(ProbeStage::LoaderLock))
                    return false;
                // IsSystemModuleFromPath does not reenter GetModuleFileNameW; it only reads the path we just got.
                auto sysModule = NativeSymbolResolver::Instance().IsSystemModuleFromPath(imageBase, modulePath);
                isSystemModule = sysModule.value_or(false);
                classified     = sysModule.has_value();
            }
        }

        if (classified)
        {
            // Mirror production walker's frameIp aggregation: non-system
            // modules collapse to the image base (per-module aggregation);
            // system modules expose the function entry (per-function).
            if (!isSystemModule)
            {
                frameIp = static_cast<UINT_PTR>(imageBase);
            }
            else
            {
                frameIp = (rtFunc != nullptr) ? static_cast<UINT_PTR>(imageBase + rtFuncBegin)
                                              : static_cast<UINT_PTR>(req.staged_ctx.Rip);
            }
        }
        else if (imageBase != 0)
        {
            // Classification failed (GetModuleFileNameW returned 0 or
            // sysModule was nullopt) but we still have an image base.
            // Match production walker: prefer function-entry IP over raw
            // Rip so the frame remains symbolizable downstream.
            frameIp = (rtFunc != nullptr) ? static_cast<UINT_PTR>(imageBase + rtFuncBegin)
                                          : static_cast<UINT_PTR>(req.staged_ctx.Rip);
        }
        // else: imageBase == 0 - frameIp stays as raw Rip set above.

        req.staged_frame.instructionPointer = frameIp;

        // Step 4: Unwind one frame in place. SEH-guarded for corrupt
        // unwind data on the suspended target's stack.
        if (!StartNativeStage(ProbeStage::RtlUnwind))
            return false;
        __try
        {
            if (rtFunc == nullptr)
            {
                if (req.staged_ctx.Rsp == 0)
                    return false;
                req.staged_ctx.Rip = *reinterpret_cast<const DWORD64*>(req.staged_ctx.Rsp);
                req.staged_ctx.Rsp += 8;
            }
            else
            {
                // strictly speaking we only need to unwind if we classified as native, but the marginal cost of an
                // extra unwind on misclassified frames is likely much lower than the cost of a second SEH block, so
                // just always unwind if we have a function entry. This fortifies our probe - we probe if
                // RtlVirtualUnwind is safe to be invoked
                void*   handlerData      = nullptr;
                DWORD64 establisherFrame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, frame0Rip, rtFunc, &req.staged_ctx, &handlerData,
                                 &establisherFrame, nullptr);
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }

        if (req.staged_ctx.Rip == frame0Rip)
            return false;
    }

    return true;
}
#endif // defined(_M_AMD64)

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
