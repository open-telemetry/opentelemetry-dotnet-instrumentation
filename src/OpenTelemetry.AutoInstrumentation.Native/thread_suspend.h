// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#ifndef OTEL_PROFILER_THREAD_SUSPEND_H_
#define OTEL_PROFILER_THREAD_SUSPEND_H_

// RAII Win32 thread suspension used by both native stack walking (RTL) and
// the .NET Framework per-thread stack capture strategy.

#if defined(_WIN32)

#include <cstdint>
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
    decltype(&::OpenThread)              open                   = ::OpenThread;
    decltype(&::GetLastError)            getLastError           = ::GetLastError;
    decltype(&::CloseHandle)             close                  = ::CloseHandle;
    decltype(&::SuspendThread)           suspend                = ::SuspendThread;
    decltype(&::ResumeThread)            resume                 = ::ResumeThread;
    decltype(&::GetThreadContext)        getContext             = ::GetThreadContext;
    decltype(&::WaitForSingleObject)     wait                   = ::WaitForSingleObject;
    decltype(&::GetModuleHandleW)        getModuleHandle        = ::GetModuleHandleW;
    decltype(&::GetEnvironmentVariableW) getEnvironmentVariable = ::GetEnvironmentVariableW;
};

struct ThreadCaptureHandles
{
    HANDLE target = nullptr;
    HANDLE canary = nullptr;
};

struct ThreadSuspensionState
{
    bool resumeConfirmed = true;
};

// Borrows a capture handle and owns exactly one increment of its suspend count.
// The worker confirms suspension. Scope exit attempts one matching resume.
class ThreadSuspensionGuard
{
public:
    ThreadSuspensionGuard(HANDLE thread, const ThreadOperations& operations, ThreadSuspensionState& state) noexcept;
    ~ThreadSuspensionGuard() noexcept;
    ThreadSuspensionGuard(const ThreadSuspensionGuard&)            = delete;
    ThreadSuspensionGuard& operator=(const ThreadSuspensionGuard&) = delete;

    explicit operator bool() const noexcept
    {
        return status_ == S_OK;
    }
    // S_OK when the suspend request was accepted, S_FALSE for an exited thread, or E_FAIL.
    HRESULT Status() const noexcept
    {
        return status_;
    }

private:
    HANDLE                  thread_;
    const ThreadOperations& operations_;
    ThreadSuspensionState&  state_;
    HRESULT                 status_               = E_FAIL;
    bool                    ownsSuspendIncrement_ = false;
};

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
#endif // OTEL_PROFILER_THREAD_SUSPEND_H_
