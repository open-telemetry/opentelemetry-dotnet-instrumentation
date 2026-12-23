// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#ifndef OTEL_PROFILER_CLR_RUNTIME_CAPTURE_H_
#define OTEL_PROFILER_CLR_RUNTIME_CAPTURE_H_

// Cross-platform CLR (.NET Core / .NET 5+) runtime capture.
//
// Suspension is global, driven by the profiler API (SuspendRuntime /
// ResumeRuntime). On Windows x64 the worker confirms fallback thread suspension.
// With Pico loaded, it also probes CloseHandle after runtime suspension and
// after confirming target suspension. Fallback handles handed to the worker
// wait for runtime resume before closing.
//
// On Windows x64 only, when seedless DSS fails (e.g. thread in native
// code with no managed frames on top), we attempt a native-walk
// fallback: suspend the target via ThreadSuspensionGuard, run the RTL frame-0
// probe through StackWalkGuard (heap/STL gate + RtlLookupFunctionEntry +
// GetFunctionFromIP + loader-lock + RtlVirtualUnwind), then dispatch via
// SafeNativeWalkService (managed seed -> seeded DSS, or native frame-0 ->
// walk natively until managed boundary -> seeded DSS from there).
// No canary DSS is needed: SuspendRuntime already certifies DSS health.

#include <chrono>
#include <atomic>
#include <memory>

#include "runtime_capture.h"

#if defined(_WIN32) && defined(_M_AMD64)
#include "thread_suspend.h"
#include "stack_walk_guard.h"
#include "safe_native_walk_service.h"
#endif

namespace ProfilerStackCapture
{

class ClrRuntimeCapture final : public IRuntimeCapture
{
public:
    explicit ClrRuntimeCapture(IProfilerApi*             profilerApi,
                               std::chrono::milliseconds probeTimeout = std::chrono::milliseconds(250));
#if defined(_WIN32) && defined(_M_AMD64)
    ClrRuntimeCapture(IProfilerApi*             profilerApi,
                      std::chrono::milliseconds probeTimeout,
                      const ThreadOperations&   threadOperations);
#endif
    ~ClrRuntimeCapture() override;

    HRESULT SuspendRuntime() override;
    HRESULT PrepareCohort(CaptureDeadline deadline) override;
#if defined(_WIN32) && defined(_M_AMD64)
    CaptureDeadline NewCohortDeadline() const noexcept override
    {
        return std::chrono::steady_clock::now() + cohortBudget_;
    }
#endif
    void ResumeRuntime() noexcept override;
    bool CanStartCapture() const noexcept override;
    bool WaitForCaptureReady() noexcept override;
    void ReportPendingDiagnostic() noexcept override;
    bool IsTerminallyFaulted() const noexcept override;

    HRESULT CaptureStack(ThreadID managedThreadId, StackSnapshotCallbackContext* clientData) override;
    bool    IsReady() noexcept override;
    void    RequestShutdown() noexcept override;
    bool    WaitForShutdown() noexcept override;

private:
    IProfilerApi*        profilerApi_;
    std::atomic<HRESULT> resumeResult_ = S_OK;

#if defined(_WIN32) && defined(_M_AMD64)
    const std::chrono::milliseconds        cohortBudget_;
    const ThreadOperations                 threadOperations_;
    std::unique_ptr<StackWalkGuard>        stackWalkGuard_;
    std::unique_ptr<SafeNativeWalkService> nativeWalk_;
#endif
};

} // namespace ProfilerStackCapture

#endif // OTEL_PROFILER_CLR_RUNTIME_CAPTURE_H_
