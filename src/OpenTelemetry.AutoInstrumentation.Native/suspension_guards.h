// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#ifndef OTEL_PROFILER_SUSPENSION_GUARDS_H_
#define OTEL_PROFILER_SUSPENSION_GUARDS_H_

// std::lock_guard-shaped RAII helpers for runtime-wide and per-thread
// suspension used by the runtime-capture implementations
// (ClrRuntimeCapture / NetFxRuntimeCapture).

#include <corhlpr.h>
#include <corprof.h>

#if defined(_WIN32)
#include <windows.h>
#include "thread_suspend.h"
#endif

namespace ProfilerStackCapture
{

class IRuntimeCapture;

#if defined(_WIN32)
class StackWalkGuard;

enum class ThreadHandleCleanupResult
{
    Closed,
    Posted,
    Failed
};

// Call after all thread suspension guards have unwound. The caller waits separately.
ThreadHandleCleanupResult SettleThreadHandles(const ThreadCaptureState& state,
                                              StackWalkGuard&           worker,
                                              ThreadCaptureHandle&      first,
                                              ThreadCaptureHandle*      second = nullptr) noexcept;
#endif

// Owns the runtime suspension for one capture batch.
class RuntimeGuard
{
public:
    explicit RuntimeGuard(IRuntimeCapture* runtime);
    ~RuntimeGuard();

    RuntimeGuard(const RuntimeGuard&)            = delete;
    RuntimeGuard& operator=(const RuntimeGuard&) = delete;
    RuntimeGuard(RuntimeGuard&&)                 = delete;
    RuntimeGuard& operator=(RuntimeGuard&&)      = delete;

    bool IsActive() const
    {
        return active_;
    }
    HRESULT Resume() noexcept;

private:
    IRuntimeCapture* runtime_;
    bool             active_ = false;
};

} // namespace ProfilerStackCapture

#endif // OTEL_PROFILER_SUSPENSION_GUARDS_H_
