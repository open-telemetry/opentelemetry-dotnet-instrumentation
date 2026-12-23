// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#ifndef OTEL_PROFILER_SUSPENSION_GUARDS_H_
#define OTEL_PROFILER_SUSPENSION_GUARDS_H_

// std::lock_guard-shaped RAII helpers for runtime-wide and per-thread
// suspension used by the runtime-capture implementations
// (ClrRuntimeCapture / NetFxRuntimeCapture).

#include <corhlpr.h>
#include <corprof.h>
#include "profiler_api.h"

#if defined(_WIN32)
#include <windows.h>
#include "thread_suspend.h"
#endif

namespace ProfilerStackCapture
{

class IRuntimeCapture;

#if defined(_WIN32)
class StackWalkGuard;

// Owns the opened handles until the suspension guards have attempted release.
// Declare before those guards so release precedes the worker handoff.
class RequestGuard
{
public:
    explicit RequestGuard(StackWalkGuard& worker,
                          bool            includeCanary = false,
                          CaptureDeadline deadline      = (CaptureDeadline::max)());
    ~RequestGuard() noexcept;
    RequestGuard(const RequestGuard&)            = delete;
    RequestGuard& operator=(const RequestGuard&) = delete;

    explicit operator bool() const noexcept
    {
        return active_;
    }
    HRESULT                     Open(DWORD osThreadId, HANDLE& handle, bool canary = false);
    const ThreadCaptureHandles& BorrowHandles() const noexcept
    {
        return handles_;
    }
    ThreadSuspensionState& SuspensionState() noexcept
    {
        return state_;
    }

private:
    StackWalkGuard&       worker_;
    bool                  active_;
    ThreadCaptureHandles  handles_;
    ThreadSuspensionState state_;
};
#endif

// Owns the runtime suspension for one capture batch. A finite budget starts
// before SuspendRuntime (250 ms by default on the budgeted Windows paths).
// If suspension consumes the allowance, skip capture and still resume once.
// This is a best-effort admission limit, not a timeout on suspension or resume.
class CohortGuard
{
public:
    explicit CohortGuard(IRuntimeCapture& runtime);
    ~CohortGuard() noexcept;

    CohortGuard(const CohortGuard&)            = delete;
    CohortGuard& operator=(const CohortGuard&) = delete;

    bool IsActive() const
    {
        return active_;
    }
    CaptureDeadline Deadline() const noexcept
    {
        return deadline_;
    }

private:
    IRuntimeCapture& runtime_;
    CaptureDeadline  deadline_;
    bool             active_;
};

} // namespace ProfilerStackCapture

#endif // OTEL_PROFILER_SUSPENSION_GUARDS_H_
