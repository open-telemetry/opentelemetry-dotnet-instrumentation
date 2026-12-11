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
ThreadHandleCleanupResult SettleThreadHandles(const ThreadCaptureState& state,
                                              StackWalkGuard&           worker,
                                              ThreadCaptureHandle&      first,
                                              ThreadCaptureHandle*      second) noexcept
{
    switch (state.Disposition())
    {
        case CloseDisposition::Direct:
            if (first.Close() && (second == nullptr || second->Close()))
                return ThreadHandleCleanupResult::Closed;
            break;
        case CloseDisposition::Worker:
            if (worker.PostClose(first, second))
                return ThreadHandleCleanupResult::Posted;
            break;
        case CloseDisposition::Abandon:
            break;
    }

    first.Abandon();
    if (second != nullptr)
        second->Abandon();
    return ThreadHandleCleanupResult::Failed;
}
#endif

RuntimeGuard::RuntimeGuard(IRuntimeCapture* runtime) : runtime_(runtime), active_(false)
{
    if (runtime_ != nullptr)
    {
        active_ = SUCCEEDED(runtime_->SuspendRuntime());
    }
}

RuntimeGuard::~RuntimeGuard()
{
    Resume();
}

HRESULT RuntimeGuard::Resume() noexcept
{
    if (!active_)
    {
        return S_FALSE;
    }

    // Mark the attempt before calling the runtime. A failed ResumeRuntime
    // must not be retried by the destructor because its effect may be unknown.
    active_ = false;
    runtime_->ResumeRuntime();
    return runtime_->IsTerminallyFaulted() ? E_FAIL : S_OK;
}

} // namespace ProfilerStackCapture
