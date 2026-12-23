// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#include "suspension_guards.h"

#include "runtime_capture.h"
#if defined(_WIN32)
#include "stack_walk_guard.h"
#endif

namespace ProfilerStackCapture
{

#if defined(_WIN32)
RequestGuard::RequestGuard(StackWalkGuard& worker, bool includeCanary, CaptureDeadline deadline)
    : worker_(worker), active_(worker.BeginRequest(includeCanary, deadline))
{
}

RequestGuard::~RequestGuard() noexcept
{
    if (!active_)
        return;

    if (state_.resumeConfirmed)
        worker_.EndRequest(handles_);
    else
        worker_.AbortRequestAfterResumeFailure();
}

HRESULT RequestGuard::Open(DWORD osThreadId, HANDLE& handle, bool canary)
{
    if (!active_)
        return E_FAIL;

    auto&      owned  = canary ? handles_.canary : handles_.target;
    const auto status = worker_.OpenRequestThread(osThreadId, owned, canary);
    if (status == S_OK)
        handle = owned;
    return status;
}
#endif

CohortGuard::CohortGuard(IRuntimeCapture& runtime)
    // Keep the deadline before suspension: a slow suspension must not receive
    // a fresh capture allowance after it returns.
    : runtime_(runtime), deadline_(runtime.NewCohortDeadline()), active_(SUCCEEDED(runtime.SuspendRuntime()))
{
}

CohortGuard::~CohortGuard() noexcept
{
    if (active_)
        runtime_.ResumeRuntime();
}

} // namespace ProfilerStackCapture
