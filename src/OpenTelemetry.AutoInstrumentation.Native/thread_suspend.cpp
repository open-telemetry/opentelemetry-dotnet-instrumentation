// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#if defined(_WIN32)

#include "thread_suspend.h"

#include <utility>

namespace ProfilerStackCapture
{

ThreadCaptureHandle::ThreadCaptureHandle(DWORD nativeThreadId, const ThreadOperations& operations) noexcept
    : operations_(operations)
    , handle_(operations_.open(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME | SYNCHRONIZE, FALSE, nativeThreadId))
{
    if (IsOpen())
        return;

    const DWORD error = operations_.getLastError();
    if (error == ERROR_INVALID_PARAMETER || error == ERROR_NOT_FOUND)
        openFailure_ = S_FALSE;
}

ThreadCaptureHandle::~ThreadCaptureHandle() noexcept
{
    Close();
}

bool ThreadCaptureHandle::Close() noexcept
{
    return !IsOpen() || operations_.close(std::exchange(handle_, nullptr)) != FALSE;
}

void ThreadCaptureHandle::Abandon() noexcept
{
    (void)Release();
}

HANDLE ThreadCaptureHandle::Release() noexcept
{
    return std::exchange(handle_, nullptr);
}

ThreadSuspensionGuard::ThreadSuspensionGuard(const ThreadCaptureHandle& thread, ThreadCaptureState& state) noexcept
    : thread_(thread), state_(state)
{
    if (!thread_)
    {
        return;
    }

    const DWORD waitResult = thread_.operations_.wait(thread_.handle_, 0);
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
    previousSuspendCount_ = thread_.operations_.suspend(thread_.handle_);
    if (previousSuspendCount_ == static_cast<DWORD>(-1))
    {
        if (thread_.operations_.wait(thread_.handle_, 0) == WAIT_OBJECT_0)
            status_ = S_FALSE;
        return;
    }

    ownsSuspendIncrement_ = true;
    context_.ContextFlags = CONTEXT_FULL;
    if (thread_.operations_.getContext(thread_.handle_, &context_) == FALSE)
    {
        if (thread_.operations_.wait(thread_.handle_, 0) == WAIT_OBJECT_0)
        {
            // A terminated thread has no suspend count left to release.
            ownsSuspendIncrement_ = false;
            status_               = S_FALSE;
        }
        else
        {
            state_.RecordContextFailureAfterSuspend();
        }
        return;
    }

    status_ = S_OK;
}

ThreadSuspensionGuard::~ThreadSuspensionGuard() noexcept
{
    if (!ownsSuspendIncrement_)
        return;

    // Never retry ResumeThread. A mismatched return may mean another actor
    // changed the suspend count, so a second call could remove its increment.
    const DWORD resumeResult = thread_.operations_.resume(thread_.handle_);
    if (resumeResult == static_cast<DWORD>(-1) || resumeResult != previousSuspendCount_ + 1)
    {
        if (thread_.operations_.wait(thread_.handle_, 0) != WAIT_OBJECT_0)
            state_.RecordThreadResumeFailure();
    }
}

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
