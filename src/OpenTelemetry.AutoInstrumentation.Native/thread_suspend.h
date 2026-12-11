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
    decltype(&::OpenThread)          open         = ::OpenThread;
    decltype(&::GetLastError)        getLastError = ::GetLastError;
    decltype(&::CloseHandle)         close        = ::CloseHandle;
    decltype(&::SuspendThread)       suspend      = ::SuspendThread;
    decltype(&::ResumeThread)        resume       = ::ResumeThread;
    decltype(&::GetThreadContext)    getContext   = ::GetThreadContext;
    decltype(&::WaitForSingleObject) wait         = ::WaitForSingleObject;
};

enum class CloseDisposition : uint8_t
{
    Direct,
    Worker,
    Abandon
};

// One target's cleanup disposition, shared by its suspension guards and probes.
class ThreadCaptureState
{
public:
    enum class ContextFailureCleanup : uint8_t
    {
        Direct,
        Worker
    };

    explicit ThreadCaptureState(ContextFailureCleanup contextFailureCleanup = ContextFailureCleanup::Direct) noexcept
        : contextFailureCleanup_(contextFailureCleanup)
    {
    }

    void RequireWorkerClose() noexcept
    {
        if (disposition_ != CloseDisposition::Abandon)
            disposition_ = CloseDisposition::Worker;
    }

    void RecordCloseProbeSuccess() noexcept
    {
        if (disposition_ == CloseDisposition::Worker)
            disposition_ = CloseDisposition::Direct;
    }

    void RecordContextFailureAfterSuspend() noexcept
    {
        if (contextFailureCleanup_ == ContextFailureCleanup::Worker)
            RequireWorkerClose();
    }

    void RecordThreadResumeFailure() noexcept
    {
        disposition_ = CloseDisposition::Abandon;
    }

    CloseDisposition Disposition() const noexcept
    {
        return disposition_;
    }

private:
    ContextFailureCleanup contextFailureCleanup_;
    CloseDisposition      disposition_ = CloseDisposition::Direct;
};

// Owns an open thread handle through suspension and cleanup.
class ThreadCaptureHandle
{
public:
    ThreadCaptureHandle(DWORD nativeThreadId, const ThreadOperations& operations) noexcept;
    ~ThreadCaptureHandle() noexcept;
    ThreadCaptureHandle(const ThreadCaptureHandle&)            = delete;
    ThreadCaptureHandle& operator=(const ThreadCaptureHandle&) = delete;

    explicit operator bool() const noexcept
    {
        return IsOpen();
    }
    // S_OK while open, S_FALSE for a missing thread, or E_FAIL otherwise.
    HRESULT Status() const noexcept
    {
        return IsOpen() ? S_OK : openFailure_;
    }
    bool Close() noexcept;
    // Disarm synchronous cleanup when the handle cannot safely be closed.
    void Abandon() noexcept;

private:
    friend class StackWalkGuard;
    friend class ThreadSuspensionGuard;

    HANDLE Release() noexcept;
    bool   IsOpen() const noexcept
    {
        return IsValidThreadHandle(handle_);
    }

    const ThreadOperations& operations_;
    HANDLE                  handle_;
    HRESULT                 openFailure_ = E_FAIL;
};

// Borrows a capture handle and owns exactly one increment of its suspend count.
// Acquisition checks thread liveness and gets its context. Scope exit releases
// any suspend count still owed and records an unconfirmed resume.
class ThreadSuspensionGuard
{
public:
    ThreadSuspensionGuard(const ThreadCaptureHandle& thread, ThreadCaptureState& state) noexcept;
    ~ThreadSuspensionGuard() noexcept;
    ThreadSuspensionGuard(const ThreadSuspensionGuard&)            = delete;
    ThreadSuspensionGuard& operator=(const ThreadSuspensionGuard&) = delete;

    explicit operator bool() const noexcept
    {
        return status_ == S_OK;
    }
    // S_OK with a usable context, S_FALSE for an exited thread, or E_FAIL.
    HRESULT Status() const noexcept
    {
        return status_;
    }
    const CONTEXT& Context() const noexcept
    {
        return context_;
    }

private:
    const ThreadCaptureHandle& thread_;
    ThreadCaptureState&        state_;
    HRESULT                    status_               = E_FAIL;
    DWORD                      previousSuspendCount_ = 0;
    CONTEXT                    context_              = {};
    bool                       ownsSuspendIncrement_ = false;
};

} // namespace ProfilerStackCapture

#endif // defined(_WIN32)
#endif // OTEL_PROFILER_THREAD_SUSPEND_H_
