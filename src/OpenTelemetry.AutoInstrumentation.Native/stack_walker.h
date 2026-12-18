// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#ifndef OTEL_PROFILER_STACK_WALKER_H_
#define OTEL_PROFILER_STACK_WALKER_H_

#include <corhlpr.h>
#include <corprof.h>
#include <cstdint>
#include <functional>
#include <unordered_set>
#include "string_utils.h"

namespace continuous_profiler
{
/// @brief Forward declaration of per-frame data contract delivered to the consumer during stack capture.
struct CapturedFrame;

/// @brief Callback invoked per frame during stack capture.
using FrameCallback = std::function<HRESULT(CapturedFrame* frame)>;

enum class SamplingType : int32_t
{
    Continuous      = 1,
    SelectedThreads = 2
};

/// @brief Context passed to IStackWalker::CaptureStacks.
/// Replaces the void* parameter with a typed contract.
struct StackCaptureRequest
{
    FrameCallback onFrame;
    SamplingType  samplingType = SamplingType::Continuous;
};

/// @brief Minimal interface consumed by ContinuousProfiler.
/// Hides strategy selection, suspension model, native walk details,
/// and platform-specific concerns from the sampling loop.
class IStackWalker
{
public:
    virtual ~IStackWalker() = default;

    /// @brief Capture stacks for the given threads.
    /// Implementation owns all suspension/resume logic.
    virtual HRESULT CaptureStacks(const std::unordered_set<ThreadID>& threads, StackCaptureRequest* request) = 0;

    /// @brief Wait outside capture locks for the next cohort. False ends periodic sampling.
    virtual bool WaitForCaptureReady() noexcept
    {
        return true;
    }

    /// @brief Request terminal shutdown, stop admitting capture work, and release implementation-specific waiters.
    /// Must be idempotent and non-blocking, and must not destroy the stable callback target.
    virtual void RequestShutdown() noexcept = 0;

    /// @brief Wait for workers that can still use CLR state after RequestShutdown.
    /// Returns false if native thread handles must be retained past shutdown.
    virtual bool WaitForShutdown() noexcept = 0;

    /// @brief Resolve a native IP to a human-readable symbol name.
    virtual HRESULT ResolveNativeSymbolName(UINT_PTR instructionPointer, trace::WSTRING& outName) = 0;
};

/// @brief Lifecycle events forwarded from CLR callbacks.
class IThreadLifecycleListener
{
public:
    virtual ~IThreadLifecycleListener() = default;
    virtual void OnThreadCreated(ThreadID threadId) {}
    virtual void OnThreadDestroyed(ThreadID threadId) {}
    virtual void OnThreadNameChanged(ThreadID threadId, ULONG cchName, WCHAR name[]) {}
    virtual void OnThreadAssignedToOSThread(ThreadID managedThreadId, DWORD osThreadId) {}
};

} // namespace continuous_profiler

#endif // OTEL_PROFILER_STACK_WALKER_H_
