// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#if defined(_WIN32)

#include "thread_suspend.h"

namespace ProfilerStackCapture
{

ThreadSuspensionGuard::ThreadSuspensionGuard(HANDLE                  thread,
                                             const ThreadOperations& operations,
                                             ThreadSuspensionState&  state) noexcept
    : thread_(thread), operations_(operations), state_(state)
{
    if (!IsValidThreadHandle(thread_))
    {
        return;
    }

    const DWORD waitResult = operations_.wait(thread_, 0);
    if (waitResult == WAIT_OBJECT_0)
    {
        status_ = S_FALSE;
        return;
    }
    if (waitResult != WAIT_TIMEOUT)
    {
        return;
    }

    // The thread can still exit between the liveness check and SuspendThread.
    if (operations_.suspend(thread_) == static_cast<DWORD>(-1))
    {
        if (operations_.wait(thread_, 0) == WAIT_OBJECT_0)
            status_ = S_FALSE;
        return;
    }

    ownsSuspendIncrement_ = true;
    status_               = S_OK;
}

ThreadSuspensionGuard::~ThreadSuspensionGuard() noexcept
{
    if (!ownsSuspendIncrement_)
        return;

    // A successful call decrements at most one count. Any remaining counts
    // belong to other suspenders. A terminated thread needs no further release.
    if (operations_.resume(thread_) == static_cast<DWORD>(-1) && operations_.wait(thread_, 0) != WAIT_OBJECT_0)
        state_.resumeConfirmed = false;
}

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
