// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#ifndef OTEL_PROFILER_THREAD_SUSPEND_H_
#define OTEL_PROFILER_THREAD_SUSPEND_H_

// RAII Win32 thread suspension used by both native stack walking (RTL) and
// the .NET Framework per-thread stack capture strategy.

#if defined(_WIN32)

#include <windows.h>

namespace ProfilerStackCapture
{
/// <summary>
/// Win32 thread handle validity check.
///
/// OpenThread / OpenProcess return NULL on failure (not INVALID_HANDLE_VALUE);
/// CreateFile-family APIs return INVALID_HANDLE_VALUE.  Code that consumes
/// either family must reject both sentinels to be correct.
/// </summary>
inline bool IsValidThreadHandle(HANDLE h) noexcept
{
    return h != nullptr && h != INVALID_HANDLE_VALUE;
}

struct ThreadOperations
{
    decltype(&::OpenThread)       open       = ::OpenThread;
    decltype(&::CloseHandle)      close      = ::CloseHandle;
    decltype(&::SuspendThread)    suspend    = ::SuspendThread;
    decltype(&::ResumeThread)     resume     = ::ResumeThread;
    decltype(&::GetThreadContext) getContext = ::GetThreadContext;
};

// Handle ownership outlives the thread suspension that uses it.
class ThreadHandle
{
public:
    explicit ThreadHandle(const ThreadOperations& operations) noexcept;
    ~ThreadHandle() noexcept;
    ThreadHandle(const ThreadHandle&)            = delete;
    ThreadHandle& operator=(const ThreadHandle&) = delete;
    ThreadHandle(ThreadHandle&& other) noexcept;
    ThreadHandle& operator=(ThreadHandle&&) = delete;

    bool Open(DWORD nativeThreadId) noexcept;
    bool Close() noexcept;

private:
    friend class ThreadGuard;

    const ThreadOperations& operations_;
    HANDLE                  handle_ = nullptr;
};

// Borrows an open handle and owns exactly one increment of its suspend count.
class ThreadGuard
{
public:
    ThreadGuard(const ThreadHandle& thread, bool& resumeFailed) noexcept;
    ~ThreadGuard() noexcept;
    ThreadGuard(const ThreadGuard&)            = delete;
    ThreadGuard& operator=(const ThreadGuard&) = delete;

    bool IsAcquired() const noexcept
    {
        return suspended_;
    }
    bool GetContext(CONTEXT& ctx) const noexcept;

private:
    const ThreadHandle& thread_;
    bool&               resumeFailed_;
    bool                suspended_;
};

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
#endif // OTEL_PROFILER_THREAD_SUSPEND_H_
