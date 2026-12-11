// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#ifndef OTEL_PROFILER_STACK_WALK_GUARD_H_
#define OTEL_PROFILER_STACK_WALK_GUARD_H_

#if defined(_WIN32)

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

// Park-then-pump safety gate for stack-walk operations, implemented as a
// fixed state machine with one dedicated worker thread.
//
// Rationale:
//   The caller will suspend the runtime or an arbitrary target thread (and,
//   for the DSS check, a canary thread) at an unknown point. A suspended
//   thread may hold global critical sections used by malloc, STL debug
//   iterators, a hooked CloseHandle, the RTL function-table lookup, or CLR
//   internals reached by DoStackSnapshot.
//   We must determine whether those CSes are currently acquirable WITHOUT
//   acquiring them on the suspending thread itself (which would deadlock).
//
//   This guard parks a worker thread that, on signal, attempts each probe
//   operation in turn. If a probe blocks because its CS is held by the
//   suspended thread, the caller's probe_timeout fires; the caller sets the
//   abandon flag, resumes the suspended thread, and treats the round as
//   unsafe. The worker eventually unblocks, observes the abandon flag, and
//   returns to Idle without publishing a stale verdict.
//
// State machine (all transitions guarded by mutex_):
//
//   Idle --ScheduleProbe()--> Scheduled --worker observes--> Running
//     ^                                                        |
//     |                worker writes result, state=Idle        |
//     +--------------------------------------------------------+
//                                |
//          AwaitProbeResult() reads result while state==Idle
//
// Footprint scoping by architecture:
//   - CanaryDss path (STL gate + canary DSS) compiles on ALL Windows
//     targets (x86 + x64). Used by NetFx on both archs and by CLR's
//     native-walk preflight on x64 (canary == 0 path).
//   - RtlFrame0 path (frame-0 RTL composition + loader-lock probe)
//     compiles ONLY on Windows x64. RtlVirtualUnwind /
//     RtlLookupFunctionEntry have no x86 equivalent, so the entire RTL
//     machinery - public API methods, ProbeKind::RtlFrame0 enum value,
//     ProbeRequest staging fields, RunRtlFrame0Checks - is gated by
//     `#if defined(_M_AMD64)` so x86 incurs zero footprint and zero
//     binary weight from a feature it cannot use.
//
// Probe taxonomy:
//   The worker runs the CloseHandle check first for that probe kind, to
//   minimize the suspended interval if its fence is held. For other request
//   kinds it runs the STL gate first (compulsory, hardcoded: heap CS + STL
//   iterator/debug-list CS acquirability). Cooperative - if abandon_ is set,
//   the worker bails before further work. After the gate passes, the worker
//   dispatches on req.kind:
//
//     CanaryDss  - DoStackSnapshot on a separate "coast clear" thread;
//                  certifies process-wide DSS health for callers without
//                  a runtime-suspension shield (NetFx).
//
//     CloseHandle - calls CloseHandle on a disposable handle opened by the
//                   probe worker. Used after runtime or target suspension to
//                   detect a fence held by a suspended thread.
//
//     RtlFrame0  - (x64 only) Cooperative native frame-0 composition on
//                  the target thread. Walks RtlLookupFunctionEntry +
//                  classification + loader-lock probe + (if native)
//                  RtlVirtualUnwind, checkpointing abandon_ at each
//                  loader/RTL/CLR CS boundary. On success the worker
//                  stages the decoded frame and the unwound (frame-1)
//                  CONTEXT in ProbeRequest; the worker publication step
//                  commits them under mutex_ to the caller's *ctx_inout
//                  and *frame_out iff !abandon_.
class StackWalkGuard
{
    friend class StackWalkGuardTestPeer;

public:
    enum class ProbeResult : uint8_t
    {
        Success = 0,
        Failed,
        Stopping,

        HeapOrStlLockTimeout,
        CloseHandleProbeTimeout,
        CanaryDssTimeout,
#if defined(_M_AMD64)
        RtlLookupTimeout,
        ClrIpMapTimeout,
        LoaderLockTimeout,
        RtlUnwindTimeout,
#endif
    };

    static const char* ProbeResultName(ProbeResult result) noexcept;

    StackWalkGuard(IProfilerApi*             profilerApi,
                   std::chrono::milliseconds park_timeout,
                   std::chrono::milliseconds probe_timeout,
                   ThreadOperations          threadOperations = {});
    ~StackWalkGuard();

    StackWalkGuard(const StackWalkGuard&)            = delete;
    StackWalkGuard& operator=(const StackWalkGuard&) = delete;

    // Closes probe admission and wakes Schedule/Await callers. A probe already inside a foreign call is abandoned.
    // The worker exits when the call returns. Only WaitForShutdown joins it.
    void RequestShutdown() noexcept;

    // Waits for the worker to leave CLR/RTL code and terminate. Call RequestShutdown first.
    void WaitForShutdown() noexcept;

    // Returns false if a worker still in the CloseHandle probe was retained
    // until process exit. Workers that may call CLR APIs must still join.
    static bool WaitForShutdown(std::unique_ptr<StackWalkGuard>& guard, DWORD closeHandleTimeoutMs = 1000) noexcept;

    // Waits until the worker has initialized its profiler API context and is ready to accept probes.
    // Returns false when initialization failed or shutdown was requested before readiness.
    bool WaitForInitialization() noexcept;

    // Schedule/Await is a single-flight protocol: callers pair each successful
    // Schedule with one Await before scheduling another request.
    // CanaryDss: STL gate + (if canary != 0) DSS on a coast-clear thread.
    // canary == 0 reduces to STL-only.
    // Available on all Windows architectures.
    bool ScheduleDssProbe(ThreadID canary = 0);

    // Calls CloseHandle on the dedicated probe worker while capture targets
    // are suspended. The worker opens a disposable handle to itself and owns
    // that handle through the close attempt.
    bool        ScheduleCloseHandleProbe();
    ProbeResult ProbeCloseHandle();
    bool        ProbeCloseHandle(ThreadCaptureState& state);

    enum class CloseResult : uint8_t
    {
        Closed,
        Unconfirmed, // Accepted by the worker, but the wait ended without a verdict.
        Failed,      // The worker reported a close failure.
    };

    // The capture caller can post one or two handles while an abandoned probe drains.
    // Success transfers ownership of all supplied handles to the worker.
    bool PostClose(ThreadCaptureHandle& first, ThreadCaptureHandle* second = nullptr) noexcept;

    // Call after a successful post, before posting again. The wait is bounded
    // for the whole request. Accepted handles stay with the worker on timeout.
    CloseResult WaitForClose() noexcept;
    bool        HasCloseFailed() const noexcept;

    // Shared verdict path. Returns Success iff every requested check
    // completed successfully. On timeout sets the abandon flag and returns
    // a timeout result mapped from the worker's last published probe stage.
    ProbeResult AwaitProbeResult();

    // Capture admission is open only when the worker and close slot are idle.
    bool IsIdle() const noexcept;
    // Call outside capture locks. Returns false on shutdown or worker failure.
    bool WaitForCaptureReady() noexcept;

#if defined(_M_AMD64)
    // RtlFrame0 probe (x64 only).
    //
    // Contract:
    //   ScheduleRtlFrame0Probe + AwaitRtlFrame0ProbeResult != Success:
    //       hazard / abandoned / failed. *ctx and *frame are NOT written.
    //       Caller must abort the round.
    //   ScheduleRtlFrame0Probe + AwaitRtlFrame0ProbeResult == Success:
    //       *frame holds decoded frame-0.
    //       *ctx holds either the managed seed context or the unwound
    //       frame-1 context for native continuation.
    bool ScheduleRtlFrame0Probe(CONTEXT* ctx, continuous_profiler::CapturedFrame* frame);

    // Alias for symmetry; identical to AwaitProbeResult().
    ProbeResult AwaitRtlFrame0ProbeResult();
#endif // defined(_M_AMD64)

private:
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
        CanaryDss, // STL gate + optional canary DSS
#if defined(_M_AMD64)
        RtlFrame0, // STL gate + cooperative RTL frame-0 walk (x64 only)
#endif
    };

    // Zero-alloc work item handed from the scheduling thread to the
    // worker. All members are scalars / PODs / NON-OWNING pointers, so
    // the latch copy in Schedule() is a trivially-copyable memcpy with
    // no allocation on the (suspending) caller thread.
    struct ProbeRequest
    {
        ProbeKind kind = ProbeKind::None;

        // CanaryDss payload.
        ThreadID canary = 0;

#if defined(_M_AMD64)
        // RtlFrame0 payload (x64 only, borrowed, non-owning).
        // Commit-only borrowed outputs. The scheduling thread snapshots
        // input into staged_ctx before publishing the request, so the worker
        // never reads caller-owned storage. The worker publication step writes
        // through these pointers under mutex_, ONLY when the probe succeeds AND
        // !abandon_, copying from the staged_* fields below.
        CONTEXT*                            ctx_inout = nullptr;
        continuous_profiler::CapturedFrame* frame_out = nullptr;

        // RtlFrame0 worker-owned staging area (x64 only). The scheduling
        // thread copies *ctx_inout into staged_ctx before
        // publishing the request. The worker operates on staged_ctx
        // exclusively (RtlVirtualUnwind mutates in place).
        // The staged_* fields are committed to *ctx_inout / *frame_out
        // by the worker publication step under mutex_ iff the probe succeeds.
        CONTEXT                            staged_ctx   = {};
        continuous_profiler::CapturedFrame staged_frame = {};
#endif // defined(_M_AMD64)
    };

    enum class ProbeStage : uint8_t
    {
        None,
        HeapOrStlGate,
        CloseHandle,
        CanaryDss,
#if defined(_M_AMD64)
        RtlLookup,
        ClrIpMap,
        LoaderLock,
        RtlUnwind,
#endif
    };

    // Common park-then-latch transport shared by both ScheduleXxx() entry
    // points. Copies req by value under mutex_; no allocation on the
    // scheduling (suspending) thread.
    bool Schedule(const ProbeRequest& req, std::chrono::milliseconds waitTimeout);
    bool IsIdleLocked() const noexcept;

    void WorkerLoop() noexcept;
    void WorkerLoopCore();
    void ProcessRequests();
    bool RunChecks(ProbeRequest& req); // dispatch on req.kind; may stage outputs
    bool RunCloseHandleChecks();
    bool RunCanaryChecks(ThreadID canary) noexcept; // heap envelope + optional canary DSS
#if defined(_M_AMD64)
    bool RunRtlFrame0Checks(ProbeRequest& req) noexcept; // cooperative RTL frame-0 (x64 only)
#endif

    void SetStage(ProbeStage stage) noexcept
    {
        active_stage_.store(stage, std::memory_order_relaxed);
    }

    ProbeStage GetStage() const noexcept
    {
        return active_stage_.load(std::memory_order_relaxed);
    }

    static ProbeResult TimeoutResultForStage(ProbeStage stage) noexcept;

    // Owns the accepted handles. The current handle stays in the slot during
    // its close, and handles remaining at shutdown are left for process teardown.
    struct WorkerCloseRequest
    {
        HANDLE current = nullptr;
        HANDLE next    = nullptr;

        bool Empty() const noexcept
        {
            return current == nullptr;
        }
    };

    IProfilerApi*             api_;
    std::chrono::milliseconds park_timeout_;
    std::chrono::milliseconds probe_timeout_;
    ThreadOperations          threadOperations_;

    mutable std::mutex      mutex_;
    std::condition_variable cv_;
    State                   state_ = State::Starting;

    ProbeRequest       req_;
    WorkerCloseRequest closeRequest_;
    bool               closeFailed_ = false;

    bool abandon_ = false;

    // Final verdict. Written under mutex_ by AwaitProbeResult() on timeout
    // or by WorkerLoop() on normal completion.
    ProbeResult result_ = ProbeResult::Failed;

    // Worker-stage breadcrumb used only to classify timeout results.
    std::atomic<ProbeStage> active_stage_{ProbeStage::None};

    std::unique_ptr<std::thread> worker_;
    HMODULE                      moduleReference_ = nullptr;
};

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
#endif // OTEL_PROFILER_STACK_WALK_GUARD_H_
