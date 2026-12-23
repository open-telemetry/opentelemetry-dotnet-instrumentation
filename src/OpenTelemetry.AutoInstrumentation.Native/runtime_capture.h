// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#ifndef OTEL_PROFILER_RUNTIME_CAPTURE_H_
#define OTEL_PROFILER_RUNTIME_CAPTURE_H_

// IRuntimeCapture: the runtime-flavor-specific seam used by the stack
// capture orchestrator.  Replaces ISuspensionPolicy.
//
// Each implementation owns its own per-thread story end-to-end; the
// orchestrator sees four lifecycle/capture verbs:
//   * SuspendRuntime / PrepareCohort / ResumeRuntime (driven by CohortGuard)
//   * CaptureStack(managedTid, ctx)   (CLR or NetFx decides internally)
//   * OnThreadXxx                     (lifecycle hooks, default no-op)
//   * RequestShutdown / WaitForShutdown (terminal cancellation and join)

#include <memory>
#include <cstddef>
#include <corhlpr.h>
#include <corprof.h>

#include "profiler_api.h"

namespace ProfilerStackCapture
{

class IRuntimeCapture
{
public:
    virtual ~IRuntimeCapture() = default;

    /// <summary>
    /// Bring the runtime to a state where one or more stacks can be walked.
    /// ClrRuntimeCapture: profiler-API SuspendRuntime for seedless DSS.
    /// NetFxRuntimeCapture: reserves the probe worker for per-thread capture.
    /// </summary>
    virtual HRESULT SuspendRuntime() = 0;

    // Absolute admission deadline, obtained before SuspendRuntime so suspension
    // latency consumes the same budget as capture. Expiration stops new work;
    // it cannot interrupt an API call or remove the obligation to resume.
    virtual CaptureDeadline NewCohortDeadline() const noexcept
    {
        return (CaptureDeadline::max)();
    }

    // Runs after CohortGuard has armed the matching resume.
    virtual HRESULT PrepareCohort(CaptureDeadline)
    {
        return S_OK;
    }

    /// <summary>
    /// Reverse SuspendRuntime.  Must be safe to call only if SuspendRuntime
    /// succeeded (CohortGuard enforces this).
    /// </summary>
    virtual void ResumeRuntime() noexcept = 0;

    /// <summary>
    /// Check whether prior cleanup has settled before suspending anything.
    /// </summary>
    virtual bool CanStartCapture() const noexcept
    {
        return true;
    }

    // Wait outside capture locks for the runtime's worker to accept work.
    virtual bool WaitForCaptureReady() noexcept
    {
        return true;
    }

    // Sampler-only safe point, after the cohort's suspension guards unwind.
    // Implementations must also confirm their releases before entering the logger.
    virtual void ReportPendingDiagnostic() noexcept {}

    /// <summary>
    /// True after an unconfirmed suspension release or abandoned handle.
    /// Implementations must keep this state terminal for their lifetime.
    /// </summary>
    virtual bool IsTerminallyFaulted() const noexcept
    {
        return false;
    }

    /// <summary>
    /// Capture exactly one managed thread's stack. Implementations return
    /// S_OK when capture completes, S_FALSE when this target is skipped, or a
    /// failed HRESULT for a target-local failure. The orchestrator continues
    /// the cohort for all three outcomes unless clientData requests
    /// cancellation; cancellation aborts the cohort and discards its partial
    /// result. Unexpected C++ exceptions propagate to the orchestrator,
    /// which also cancels and discards the cohort.
    ///
    /// Set endCohortRequested to keep completed stacks and stop admitting
    /// members. The sampler releases its thread suspensions before cleanup.
    /// With Pico loaded or a probe still in flight, the worker owns cleanup.
    /// CLR worker cleanup waits for runtime resume. NetFx can clean up between requests.
    /// </summary>
    virtual HRESULT CaptureStack(ThreadID managedThreadId, StackSnapshotCallbackContext* clientData) = 0;

    /// <summary>
    /// Reports whether runtime-specific capture dependencies are ready for activation.
    /// Implementations without an auxiliary worker are ready by default.
    /// </summary>
    virtual bool IsReady() noexcept
    {
        return true;
    }

    // Lifecycle notifications routed from ICorProfilerCallback.
    // Default no-op; NetFxRuntimeCapture overrides for canary tracking.
    virtual void OnThreadCreated(ThreadID /*threadId*/) {}
    virtual void OnThreadDestroyed(ThreadID /*threadId*/) {}
    virtual void OnThreadNameChanged(ThreadID /*threadId*/, ULONG /*cchName*/, WCHAR /*name*/[]) {}
    virtual void OnThreadAssignedToOSThread(ThreadID /*managedThreadId*/, DWORD /*osThreadId*/) {}

    /// <summary>
    /// Terminal shutdown request. Implementations must close runtime-specific
    /// capture admission and release waiters without blocking.
    /// </summary>
    virtual void RequestShutdown() noexcept = 0;

    /// <summary>
    /// Waits for workers that can still use CLR state after RequestShutdown.
    /// Returns false if native thread handles must be retained past shutdown.
    /// </summary>
    virtual bool WaitForShutdown() noexcept = 0;
};

} // namespace ProfilerStackCapture

#endif // OTEL_PROFILER_RUNTIME_CAPTURE_H_
