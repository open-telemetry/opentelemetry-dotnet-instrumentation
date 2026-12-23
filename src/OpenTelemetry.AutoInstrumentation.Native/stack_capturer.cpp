// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#include "stack_capturer.h"

#include "clr_runtime_capture.h"
#include "runtime_capture.h"
#include "suspension_guards.h"

#include <atomic>
#include <iterator>

#if defined(_WIN32)
#include "netfx_runtime_capture.h"
#endif

#if defined(_WIN32) && defined(_M_AMD64)
#include "native_symbol_resolver_impl.h" // NativeSymbolResolver::Instance()
#endif

namespace ProfilerStackCapture
{

/// <summary>
/// PIMPL stack capturer driven by IRuntimeCapture.
/// - CLR (.NET Core / .NET 5+): global SuspendRuntime + seedless DSS, x64 native-walk fallback.
/// - .NET Framework (Windows): per-thread suspension, canary-gated probes, x64 native-walk fallback.
/// All probe and walk machinery is owned by each IRuntimeCapture instance;
/// this class only orchestrates the batch lifecycle and dispatch.
///
/// Shutdown normally propagates RequestShutdown followed by WaitForShutdown. Destruction
/// provides the same ordering as a fallback: runtime_ is declared after
/// profilerApi_ so it is destroyed first, joining its StackWalkGuard worker
/// before the IProfilerApi it references is destroyed.
///
/// Destructor chain:
///
///   StackCaptureImpl::~StackCaptureImpl()  (defaulted)
///   +-- ~runtime_                          (reverse declaration order)
///   |   +-- NetFxRuntimeCapture::~NetFxRuntimeCapture()  (defaulted)
///   |       +-- ~nativeWalk_               (stateless, trivial)
///   |       +-- ~stackWalkGuard_
///   |           +-- StackWalkGuard::~StackWalkGuard()
///   |               +-- state_ = Stopping  (under mutex)
///   |               +-- cv_.notify_all()
///   |               +-- worker_->join()    (blocks until WorkerLoop breaks)
///   +-- ~profilerApi_                      (safe - worker already joined)
/// </summary>
class StackCaptureImpl final : public IStackCapturer
{
    using StackSnapshotCallbackContext = ProfilerStackCapture::StackSnapshotCallbackContext;

public:
    StackCaptureImpl(std::unique_ptr<IProfilerApi> profilerApi, std::unique_ptr<IRuntimeCapture> runtime)
        : profilerApi_(std::move(profilerApi)), runtime_(std::move(runtime))
    {
    }

    ~StackCaptureImpl() override = default;

    HRESULT CaptureStacks(const std::unordered_set<ThreadID>& threads,
                          void*                               clientData,
                          continuous_profiler::SamplingType   samplingType) override
    {
        if (runtime_->IsTerminallyFaulted())
        {
            runtime_->ReportPendingDiagnostic();
            terminalFaulted_.store(true, std::memory_order_release);
            RequestShutdown();
        }
        if (stopping_.load(std::memory_order_acquire) || terminalFaulted_.load(std::memory_order_acquire))
        {
            return S_FALSE;
        }

        if (threads.empty())
        {
            return S_OK;
        }

        auto* callbackContext = static_cast<StackSnapshotCallbackContext*>(clientData);
        if (callbackContext == nullptr)
        {
            return E_INVALIDARG;
        }

        if (!runtime_->CanStartCapture())
        {
            return S_FALSE;
        }

        // Resolve the saved position before suspension. A thread exit must not
        // erase the resume point; enumeration order can still change with churn.
        auto& nextThreadIndex = samplingType == continuous_profiler::SamplingType::SelectedThreads
                                    ? nextSelectedThreadIndex_
                                    : nextContinuousThreadIndex_;
        nextThreadIndex %= threads.size();
        auto       thread      = std::next(threads.begin(), static_cast<std::ptrdiff_t>(nextThreadIndex));
        const auto first       = thread;
        auto       threadIndex = nextThreadIndex;

        HRESULT captureResult = E_FAIL;
        try
        {
            captureResult = [&]() -> HRESULT
            {
                // Phase 1: bring the runtime to a walkable state.
                //   ClrRuntimeCapture  -> profiler-API SuspendRuntime
                //   NetFxRuntimeCapture -> reserve worker for per-thread capture
                CohortGuard cohort(*runtime_);
                if (!cohort.IsActive())
                {
                    trace::Logger::Error("[StackCaptureImpl] Runtime suspension failed.");
                    return E_FAIL;
                }

                if (stopping_.load(std::memory_order_acquire))
                {
                    return S_FALSE;
                }
                callbackContext->deadline           = cohort.Deadline();
                callbackContext->endCohortRequested = false;
                if (const auto status = runtime_->PrepareCohort(cohort.Deadline()); FAILED(status))
                {
                    return status;
                }

                // Phase 2: per-thread capture, delegated wholesale to the runtime.
                HRESULT captureResult = S_OK;
                do
                {
                    if (stopping_.load(std::memory_order_acquire))
                    {
                        return S_FALSE;
                    }
                    if (std::chrono::steady_clock::now() >= cohort.Deadline())
                    {
                        nextThreadIndex = threadIndex;
                        break;
                    }

                    const auto current      = thread;
                    const auto currentIndex = threadIndex;
                    HRESULT    frameHr      = runtime_->CaptureStack(*current, callbackContext);

                    if (stopping_.load(std::memory_order_acquire) || callbackContext->cancellationRequested)
                    {
                        return S_FALSE;
                    }

                    // S_FALSE skips this member. A failed HRESULT is retained
                    // as the batch result, but does not discard completed
                    // members; only cancellationRequested aborts the cohort.
                    if (FAILED(frameHr) && SUCCEEDED(captureResult))
                    {
                        captureResult = frameHr;
                    }
                    if (++thread == threads.end())
                    {
                        thread = threads.begin();
                    }
                    threadIndex = (currentIndex + 1) % threads.size();
                    if (callbackContext->endCohortRequested)
                    {
                        // Retry the deferred target with a fresh budget. If it
                        // also ended a cohort on its own, give its successor a turn.
                        nextThreadIndex = current == first ? threadIndex : currentIndex;
                        break;
                    }
                    if (runtime_->IsTerminallyFaulted())
                        break;
                } while (thread != first);

                return SUCCEEDED(captureResult) ? S_OK : captureResult;
            }();
        }
        catch (const std::exception& ex)
        {
            callbackContext->cancellationRequested = true;
            if (!runtime_->IsTerminallyFaulted())
                trace::Logger::Error("[StackCaptureImpl] Exception during CaptureStacks: ", ex.what());
        }
        catch (...)
        {
            callbackContext->cancellationRequested = true;
            if (!runtime_->IsTerminallyFaulted())
                trace::Logger::Error("[StackCaptureImpl] Unknown exception during CaptureStacks.");
        }

        // The lambda and both catch paths have unwound all suspension guards.
        // Terminal cleanup failures can be reportable; failed releases are not.
        runtime_->ReportPendingDiagnostic();

        if (runtime_->IsTerminallyFaulted())
        {
            terminalFaulted_.store(true, std::memory_order_release);
            callbackContext->cancellationRequested = true;
            // A pending probe may still be inside a foreign call. Tell the
            // worker to exit when it returns, without joining it here.
            RequestShutdown();
            return S_FALSE;
        }

        return callbackContext->cancellationRequested || stopping_.load(std::memory_order_acquire) ? S_FALSE
                                                                                                   : captureResult;
    }

    bool WaitForCaptureReady() noexcept override
    {
        const bool ready = !stopping_.load(std::memory_order_acquire) && runtime_->WaitForCaptureReady();
        // Cleanup may fail after CaptureStacks returned. Its diagnostic remains
        // worker-owned until this safe point, including after a stop request.
        runtime_->ReportPendingDiagnostic();
        return ready;
    }

    bool IsReady() const noexcept override
    {
        try
        {
            return runtime_ != nullptr && !terminalFaulted_.load(std::memory_order_acquire) &&
                   !runtime_->IsTerminallyFaulted() && runtime_->IsReady();
        }
        catch (...)
        {
            return false;
        }
    }

    void RequestShutdown() noexcept override
    {
        if (!stopping_.exchange(true, std::memory_order_acq_rel))
        {
            runtime_->RequestShutdown();
        }
    }

    bool WaitForShutdown() noexcept override
    {
        const bool released = runtime_->WaitForShutdown();
        // A final cleanup failure may arrive while shutdown drains the worker.
        runtime_->ReportPendingDiagnostic();
        return released;
    }

    HRESULT ResolveNativeSymbolName(UINT_PTR instructionPointer, trace::WSTRING& outName) override
    {
#if defined(_WIN32) && defined(_M_AMD64)
        return NativeSymbolResolver::Instance().Resolve(instructionPointer, outName) ? S_OK : S_FALSE;
#else
        (void)instructionPointer;
        (void)outName;
        return E_NOTIMPL;
#endif
    }

    void OnThreadCreated(ThreadID threadId) override
    {
        runtime_->OnThreadCreated(threadId);
    }

    void OnThreadDestroyed(ThreadID threadId) override
    {
        runtime_->OnThreadDestroyed(threadId);
    }

    void OnThreadNameChanged(ThreadID threadId, ULONG cchName, WCHAR name[]) override
    {
        runtime_->OnThreadNameChanged(threadId, cchName, name);
    }

    void OnThreadAssignedToOSThread(ThreadID managedThreadId, DWORD osThreadId) override
    {
        runtime_->OnThreadAssignedToOSThread(managedThreadId, osThreadId);
    }

private:
    // Declaration order = destruction order in reverse: runtime_ destroyed
    // first (joins its StackWalkGuard worker), then profilerApi_. This
    // ensures the worker thread is joined before the API it references is
    // destroyed.
    std::unique_ptr<IProfilerApi>    profilerApi_;
    std::unique_ptr<IRuntimeCapture> runtime_;
    std::atomic_bool                 stopping_{false};
    std::atomic_bool                 terminalFaulted_{false};
    // The sampler owns a position in each stream's current thread enumeration.
    size_t nextContinuousThreadIndex_ = 0;
    size_t nextSelectedThreadIndex_   = 0;
};

// ============================================================================
// Factory
// ============================================================================

std::unique_ptr<IStackCapturer> CreateStackCapturer(ICorProfilerInfo2*               profilerInfo,
                                                    continuous_profiler::RuntimeType runtimeType)
{
    auto profilerApi = std::make_unique<ProfilerApiAdapter>(profilerInfo);

    std::unique_ptr<IRuntimeCapture> runtime;
    switch (runtimeType)
    {
        case continuous_profiler::RuntimeType::DotNetCore:
            trace::Logger::Info("[CreateStackCapturer] Initializing for .NET Core runtime.");
            runtime = std::make_unique<ClrRuntimeCapture>(profilerApi.get());
            break;

        case continuous_profiler::RuntimeType::DotNetFramework:
#if defined(_WIN32)
            trace::Logger::Info("[CreateStackCapturer] Initializing for .NET Framework runtime.");
            runtime = std::make_unique<NetFxRuntimeCapture>(profilerApi.get());
            break;
#else
            trace::Logger::Error("[CreateStackCapturer] .NET Framework runtime is only supported on Windows.");
            return nullptr;
#endif

        default:
            trace::Logger::Error("[CreateStackCapturer] Unknown runtime type.");
            return nullptr;
    }

    if (runtime == nullptr)
    {
        return nullptr;
    }

    return CreateStackCapturer(std::move(profilerApi), std::move(runtime));
}

std::unique_ptr<IStackCapturer> CreateStackCapturer(std::unique_ptr<IProfilerApi>    profilerApi,
                                                    std::unique_ptr<IRuntimeCapture> runtime)
{
    if (runtime == nullptr)
    {
        return nullptr;
    }

    return std::make_unique<StackCaptureImpl>(std::move(profilerApi), std::move(runtime));
}

} // namespace ProfilerStackCapture
