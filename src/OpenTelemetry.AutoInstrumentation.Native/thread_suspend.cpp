// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#if defined(_WIN32)

#include "thread_suspend.h"

#include <utility>

namespace ProfilerStackCapture
{

ThreadHandle::ThreadHandle(const ThreadOperations& operations) noexcept : operations_(operations)
{
}

ThreadHandle::~ThreadHandle() noexcept
{
    Close();
}

ThreadHandle::ThreadHandle(ThreadHandle&& other) noexcept
    : operations_(other.operations_), handle_(std::exchange(other.handle_, nullptr))
{
}

bool ThreadHandle::Open(DWORD nativeThreadId) noexcept
{
    if (IsValidThreadHandle(handle_))
    {
        return false;
    }
    handle_ = operations_.open(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, nativeThreadId);
    return IsValidThreadHandle(handle_);
}

bool ThreadHandle::Close() noexcept
{
    return !IsValidThreadHandle(handle_) || operations_.close(std::exchange(handle_, nullptr)) != FALSE;
}

ThreadGuard::ThreadGuard(const ThreadHandle& thread, bool& resumeFailed) noexcept
    : thread_(thread)
    , resumeFailed_(resumeFailed)
    , suspended_(IsValidThreadHandle(thread_.handle_) &&
                 thread_.operations_.suspend(thread_.handle_) != static_cast<DWORD>(-1))
{
}

ThreadGuard::~ThreadGuard() noexcept
{
    if (suspended_ && thread_.operations_.resume(thread_.handle_) == static_cast<DWORD>(-1))
    {
        resumeFailed_ = true;
    }
}

bool ThreadGuard::GetContext(CONTEXT& ctx) const noexcept
{
    if (!suspended_)
    {
        return false;
    }
    ctx.ContextFlags = CONTEXT_FULL;
    return thread_.operations_.getContext(thread_.handle_, &ctx) != FALSE;
}

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
