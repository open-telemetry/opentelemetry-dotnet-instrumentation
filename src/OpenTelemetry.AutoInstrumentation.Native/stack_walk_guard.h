// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#ifndef OTEL_PROFILER_STACK_WALK_GUARD_H_
#define OTEL_PROFILER_STACK_WALK_GUARD_H_

#if defined(_WIN32)

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>

#include "profiler_api.h"
#include "stack_capture_types.h"
#include "thread_suspend.h"

namespace ProfilerStackCapture
{

// One probe mailbox shared by the sampler and worker. Posting moves Idle
// to Scheduled. The worker claims it, runs its stages outside the mutex,
// and returns to Idle with a staged verdict. The sampler can abandon the
// job and release its suspensions while a claimed call is still running.
//
// Each stage checks abandonment and the deadline before it enters code
// that can block. Only the sampler accepts a timely verdict and copies
// staged outputs. Stopping wakes the sampler and rejects future claims.
//
// The worker serves probes during the cohort and drains the bounded cleanup
// batch afterward, claiming one handle at a time. Each handle keeps its slot
// until its close succeeds. Shutdown and terminal abort take priority before
// each claim. An already claimed call may finish, and pending handles can
// remain open for process teardown.
class StackWalkGuard
{
    friend class RequestGuard;
    friend class StackWalkGuardTestPeer;

public:
    enum class ProbeResult : uint8_t
    {
        Success = 0,
        Failed,
        Stopping,
        ThreadExited,

        HeapOrStlLockTimeout,
        ContextTimeout,
        CloseHandleProbeTimeout,
        CanaryDssTimeout,
#if defined(_M_AMD64)
        RtlLookupTimeout,
        ClrIpMapTimeout,
        LoaderLockTimeout,
        RtlUnwindTimeout,
#endif
    };

    StackWalkGuard(IProfilerApi*             profilerApi,
                   std::chrono::milliseconds probe_timeout,
                   ThreadOperations          threadOperations = {});
    ~StackWalkGuard();

    StackWalkGuard(const StackWalkGuard&)            = delete;
    StackWalkGuard& operator=(const StackWalkGuard&) = delete;

    // Closes admission to probes and handle closes, wakes the sampler, and
    // abandons any probe verdict. The worker exits after any claimed call returns.
    void RequestShutdown() noexcept;
    void StopAfterResumeFailure(HRESULT status = E_FAIL) noexcept;

    // Failure paths attach scalar thread IDs; only sampler safe points report.
    void SetDiagnosticThread(ThreadID managedThreadId, DWORD osThreadId, DWORD canaryOsThreadId = 0) noexcept;
    void RecordThreadFailure(HRESULT  status,
                             ThreadID managedThreadId,
                             DWORD    osThreadId,
                             DWORD    canaryOsThreadId = 0) noexcept;
    void ReportPendingDiagnostic() noexcept;

    // Waits for the worker to leave CLR/RTL code and terminate. Call RequestShutdown first.
    void WaitForShutdown() noexcept;

    // Returns false when native thread handles must be retained until process
    // exit. Waits for any worker operation that can still enter the CLR.
    static bool WaitForShutdown(std::unique_ptr<StackWalkGuard>& guard, DWORD closeHandleTimeoutMs = 1000) noexcept;

    // Waits until the worker has initialized its profiler API context and is ready to accept probes.
    // Returns false when initialization failed or shutdown was requested before readiness.
    bool WaitForInitialization() noexcept;

    // The sampler pairs each successful post with one await before posting again.
    // CanaryDss: STL gate + (if canary != 0) DSS on a coast-clear thread.
    // canary == 0 reduces to STL-only.
    // Available on all Windows architectures.
    bool PostDssProbe(ThreadID canary = 0, CaptureDeadline deadline = (CaptureDeadline::max)());

    // Calls CloseHandle on the dedicated probe worker while capture targets
    // are suspended. The worker opens a disposable handle to itself and owns
    // that handle through the close attempt.
    bool PostCloseHandleProbe(CaptureDeadline deadline = (CaptureDeadline::max)());

    // Runtime-wide suspension defers worker cleanup until the end of the cohort.
    bool BeginCohort(bool closeBetweenRequests = false) noexcept;
    void EndCohort() noexcept;
    bool PostThreadPreparation(ThreadCaptureHandles borrowed, CONTEXT& context, CaptureDeadline deadline);
    bool HasFailed() const noexcept;

    // Shared verdict path. Returns Success iff every requested check
    // completed successfully. On timeout sets the abandon flag and returns
    // a timeout result mapped from the worker's last published probe stage.
    ProbeResult AwaitProbeResult(CaptureDeadline deadline = (CaptureDeadline::max)());

    // A new cohort can start only after the worker has drained the prior cohort.
    bool IsIdle() const noexcept;
    // Call outside capture locks. Returns false on shutdown or worker failure.
    bool WaitForCaptureReady() noexcept;

#if defined(_M_AMD64)
    // Immutable startup decision, published before the worker starts.
    bool IsCloseHandleProbeEnabled() const noexcept
    {
        return closeHandleProbeEnabled_;
    }

    // RtlFrame0 probe (x64 only).
    //
    // Contract:
    //   PostRtlFrame0Probe + AwaitProbeResult != Success:
    //       hazard / abandoned / failed. *ctx and *frame are NOT written.
    //       Caller must abort the round.
    //   PostRtlFrame0Probe + AwaitProbeResult == Success:
    //       *frame holds decoded frame-0.
    //       *ctx holds either the managed seed context or the unwound
    //       frame-1 context for native continuation.
    bool PostRtlFrame0Probe(CONTEXT&                            ctx,
                            continuous_profiler::CapturedFrame& frame,
                            CaptureDeadline                     deadline = (CaptureDeadline::max)());
#endif // defined(_M_AMD64)

private:
    enum class DiagnosticReason : uint8_t
    {
        None,
        ProbeFailure,
        ThreadAcquisitionFailed,
        HandleCloseFailed,
        WorkerInitializationFailed,
        WorkerException,
        ThreadResumeFailed,
        RuntimeResumeFailed,
    };

    // Owned by the guard, including after a sampler timeout. Never borrows the
    // callback context. A terminal cause takes precedence over a recoverable failure.
    struct Diagnostic
    {
        DiagnosticReason reason           = DiagnosticReason::None;
        ProbeResult      probe            = ProbeResult::Failed;
        HRESULT          status           = E_FAIL;
        ThreadID         managedThreadId  = 0;
        DWORD            osThreadId       = 0;
        DWORD            canaryOsThreadId = 0;
    };

    void               RecordDiagnosticLocked(DiagnosticReason reason,
                                              HRESULT          status = E_FAIL,
                                              ProbeResult      probe  = ProbeResult::Failed) noexcept;
    bool               TryTakeDiagnostic(Diagnostic& diagnostic) noexcept;
    static const char* ProbeResultName(ProbeResult result) noexcept;
    static const char* DiagnosticReasonName(DiagnosticReason reason) noexcept;

    enum class State : uint8_t
    {
        Starting,  // worker is initializing its profiler API context
        Idle,      // ready for a new request OR verdict published & not yet consumed
        Scheduled, // caller has staged a request; worker hasn't picked up yet
        Running,   // worker is executing probe checks
        Stopping,  // shutdown in progress
    };

    enum class ProbeKind : uint8_t
    {
        None, // no request staged
        CloseHandle,
        PrepareThreads,
        CanaryDss, // STL gate + optional canary DSS
#if defined(_M_AMD64)
        RtlFrame0, // STL gate + cooperative RTL frame-0 walk (x64 only)
#endif
    };

    enum class WorkKind : uint8_t
    {
        Quit,
        Probe,
        CloseHandle,
    };

    // Zero-alloc work item handed from the scheduling thread to the
    // worker. All members are scalars / PODs / NON-OWNING pointers, so
    // the mailbox copy in PostProbe() is a trivially-copyable memcpy with
    // no allocation on the (suspending) caller thread.
    struct ProbeRequest
    {
        ProbeKind       kind         = ProbeKind::None;
        ProbeResult     failure      = ProbeResult::Failed;
        CaptureDeadline deadline     = (CaptureDeadline::max)();
        HANDLE          target       = nullptr;
        HANDLE          canaryHandle = nullptr;
        CONTEXT*        ctx_inout    = nullptr;
        CONTEXT         staged_ctx   = {};

        // CanaryDss payload.
        ThreadID canary = 0;

#if defined(_M_AMD64)
        // Only the sampler reads or writes the caller's storage. RtlFrame0
        // snapshots the input before publishing the request.
        continuous_profiler::CapturedFrame* frame_out = nullptr;

        // RtlFrame0 worker-owned staging area (x64 only). The scheduling
        // thread copies *ctx_inout into staged_ctx before
        // publishing the request. The worker operates on staged_ctx
        // exclusively (RtlVirtualUnwind mutates in place).
        // AwaitProbeResult copies the staged outputs if the probe succeeds.
        continuous_profiler::CapturedFrame staged_frame = {};
#endif // defined(_M_AMD64)
    };

    enum class ProbeStage : uint8_t
    {
        None,
        HeapOrStlGate,
        ThreadContext,
        CloseHandle,
        CanaryDss,
#if defined(_M_AMD64)
        RtlLookup,
        ClrIpMap,
        LoaderLock,
        RtlUnwind,
#endif
    };

    bool    PostProbe(const ProbeRequest& req, CaptureDeadline deadline);
    bool    BeginRequest(bool includeCanary, CaptureDeadline deadline);
    HRESULT OpenRequestThread(DWORD osThreadId, HANDLE& handle, bool canary);
    void    EndRequest(ThreadCaptureHandles released) noexcept;
    void    AbortRequestAfterResumeFailure() noexcept;
    void    StopAfterResumeFailureLocked() noexcept;
    bool    IsIdleLocked() const noexcept;
    bool    CanPostLocked() const noexcept;
    // Caller holds mutex_.
    bool IsProbeActive() const noexcept;
    bool StartNativeStage(ProbeStage stage) noexcept;
    bool CanClosePendingHandleLocked() const noexcept;

    void     WorkerLoop() noexcept;
    void     WorkerLoopCore();
    void     ProcessRequests();
    WorkKind WaitAndClaimWork(ProbeRequest& req, HANDLE& handle);
    bool     RunProbe(ProbeRequest& req);
    void     CompleteProbe(const ProbeRequest& req, bool ok);
    void     ClosePendingHandle(HANDLE handle);
    bool     RunHeapOrStlGate();
    bool     RunCloseHandleChecks();
    bool     RunThreadPreparation(ProbeRequest& req);
    bool     RunCanaryChecks(ThreadID canary);
#if defined(_M_AMD64)
    bool RunRtlFrame0Checks(ProbeRequest& req);
#endif

    void SetStage(ProbeStage stage) noexcept
    {
        active_stage_.store(stage, std::memory_order_release);
    }

    ProbeStage GetStage() const noexcept
    {
        return active_stage_.load(std::memory_order_acquire);
    }

    static ProbeResult TimeoutResultForStage(ProbeStage stage) noexcept;

    // One active request and a fixed cleanup budget. The worker drains between
    // requests when the runtime is running, or after the cohort ends.
    static constexpr size_t MaxPendingCloses = 8;

    IProfilerApi*             api_;
    std::chrono::milliseconds probe_timeout_;
    ThreadOperations          threadOperations_;
    const bool                closeHandleProbeEnabled_;

    mutable std::mutex      mutex_;
    std::condition_variable cv_;
    State                   state_ = State::Starting;

    ProbeRequest                         req_;
    size_t                               reservedCloseSlots_ = 0;
    std::array<HANDLE, MaxPendingCloses> pendingCloses_{};
    size_t                               pendingCloseCount_    = 0;
    bool                                 cohortActive_         = false;
    bool                                 closeBetweenRequests_ = false;
    bool                                 failed_               = false;
    bool                                 resumeUnconfirmed_    = false;
    bool                                 workerFinished_       = false;

    bool abandon_ = false;

    Diagnostic diagnostic_;

    // Final verdict. Written under mutex_ by AwaitProbeResult() on timeout
    // or by WorkerLoop() on normal completion.
    ProbeResult result_ = ProbeResult::Failed;

    // Last worker stage used to classify probe timeouts.
    std::atomic<ProbeStage> active_stage_{ProbeStage::None};

    std::unique_ptr<std::thread> worker_;
    HMODULE                      moduleReference_ = nullptr;
};

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
#endif // OTEL_PROFILER_STACK_WALK_GUARD_H_
