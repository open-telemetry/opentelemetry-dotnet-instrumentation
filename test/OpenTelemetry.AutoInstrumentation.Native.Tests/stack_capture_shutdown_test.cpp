#include "pch.h"

#include "../../src/OpenTelemetry.AutoInstrumentation.Native/continuous_profiler.h"
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/runtime_capture.h"
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/stack_capturer.h"
#if defined(_WIN32)
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/clr_runtime_capture.h"
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/netfx_runtime_capture.h"
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/stack_walk_guard.h"
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/suspension_guards.h"
#endif

#include <chrono>
#include <condition_variable>
#include <algorithm>
#include <functional>
#include <future>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace continuous_profiler;

#if defined(_WIN32)
namespace ProfilerStackCapture
{

class StackWalkGuardTestPeer
{
public:
    using Diagnostic       = StackWalkGuard::Diagnostic;
    using DiagnosticReason = StackWalkGuard::DiagnosticReason;

    static bool TakeDiagnostic(StackWalkGuard& guard, Diagnostic& diagnostic)
    {
        return guard.TryTakeDiagnostic(diagnostic);
    }

    static Diagnostic PendingDiagnostic(StackWalkGuard& guard)
    {
        std::lock_guard<std::mutex> lock(guard.mutex_);
        return guard.diagnostic_;
    }

    static void ParkWorker(StackWalkGuard& guard)
    {
        guard.RequestShutdown();
        guard.worker_->join();
        guard.worker_.reset();

        std::lock_guard<std::mutex> lock(guard.mutex_);
        guard.state_   = StackWalkGuard::State::Idle;
        guard.abandon_ = false;
    }

    static StackWalkGuard::ProbeResult RunWorkerUntilIdle(StackWalkGuard& guard)
    {
        guard.worker_ = std::make_unique<std::thread>([&guard]() { guard.ProcessRequests(); });
        std::unique_lock<std::mutex> lock(guard.mutex_);
        if (!guard.cv_.wait_for(lock, std::chrono::seconds(1), [&guard]() { return guard.IsIdleLocked(); }))
        {
            return StackWalkGuard::ProbeResult::Stopping;
        }

        return guard.result_;
    }

    static void AbandonClaimedProbe(StackWalkGuard& guard)
    {
        StackWalkGuard::ProbeRequest req;
        HANDLE                       handle = nullptr;
        ASSERT_EQ(StackWalkGuard::WorkKind::Probe, guard.WaitAndClaimWork(req, handle));
        EXPECT_EQ(StackWalkGuard::ProbeResult::Failed, guard.AwaitProbeResult());

        const bool ok = guard.RunProbe(req);
        EXPECT_FALSE(ok);
        EXPECT_EQ(StackWalkGuard::ProbeStage::None, guard.GetStage());
        guard.CompleteProbe(req, ok);
        EXPECT_TRUE(guard.IsIdle());
    }

    static bool WaitForWorkerExit(StackWalkGuard& guard)
    {
        return ::WaitForSingleObject(guard.worker_->native_handle(), 1000) == WAIT_OBJECT_0;
    }

    static std::vector<HANDLE> PendingCloses(StackWalkGuard& guard)
    {
        std::lock_guard<std::mutex> lock(guard.mutex_);
        const auto                  begin = guard.pendingCloses_.begin();
        return std::vector<HANDLE>(begin, begin + guard.pendingCloseCount_);
    }

#if defined(_M_AMD64)
    static DWORD64 StagedFrame0Rip(const StackWalkGuard& guard)
    {
        std::lock_guard<std::mutex> lock(guard.mutex_);
        return guard.req_.staged_ctx.Rip;
    }
#endif
};

} // namespace ProfilerStackCapture
#endif

namespace
{

enum class MidCaptureAction
{
    Pause,
    Shutdown
};

class TwoFrameStackWalker final : public IStackWalker
{
public:
    TwoFrameStackWalker(ContinuousProfiler* profiler, const MidCaptureAction action)
        : profiler_(profiler), action_(action)
    {
    }

    HRESULT CaptureStacks(const std::unordered_set<ThreadID>& threads, StackCaptureRequest* request) override
    {
        for (const auto threadId : threads)
        {
            for (UINT_PTR instructionPointer : {1u, 2u})
            {
                CapturedFrame frame{};
                frame.threadId           = threadId;
                frame.instructionPointer = instructionPointer;
                frame.isUnmanagedFrame   = true;

                const auto result = request->onFrame(&frame);
                deliveredFrames++;
                if (result != S_OK)
                {
                    return result;
                }

                if (deliveredFrames == 1)
                {
                    if (action_ == MidCaptureAction::Shutdown)
                    {
                        profiler_->Shutdown();
                    }
                    else
                    {
                        profiler_->StageThreadSamplingConfiguration(0, 0);
                    }
                }
            }
        }

        return S_OK;
    }

    HRESULT ResolveNativeSymbolName(UINT_PTR, trace::WSTRING&) override
    {
        return S_FALSE;
    }

    void RequestShutdown() noexcept override
    {
        stopped = true;
    }

    bool WaitForShutdown() noexcept override
    {
        return true;
    }

    int  deliveredFrames = 0;
    bool stopped         = false;

private:
    ContinuousProfiler* profiler_;
    MidCaptureAction    action_;
};

class CallbackRuntimeCapture final : public ProfilerStackCapture::IRuntimeCapture
{
public:
    bool IsTerminallyFaulted() const noexcept override
    {
        return terminalFaulted;
    }

    bool IsReady() noexcept override
    {
        return ready;
    }

    HRESULT SuspendRuntime() override
    {
        ++suspendCalls;
        return S_OK;
    }

    ProfilerStackCapture::CaptureDeadline NewCohortDeadline() const noexcept override
    {
        return cohortDeadline ? cohortDeadline() : ProfilerStackCapture::IRuntimeCapture::NewCohortDeadline();
    }

    void ResumeRuntime() noexcept override
    {
        ++resumeCalls;
        resumed = true;
    }

    bool WaitForCaptureReady() noexcept override
    {
        return ready;
    }

    void ReportPendingDiagnostic() noexcept override
    {
        ++reportCalls;
        if (onReport)
            onReport();
    }

    HRESULT CaptureStack(ThreadID, ProfilerStackCapture::StackSnapshotCallbackContext* context) override
    {
        captureCalls++;
        if (onCapture)
        {
            onCapture();
        }
        return ProfilerStackCapture::StackSnapshotCallbackDefault(0, 0, 0, 0, nullptr, context);
    }

    void RequestShutdown() noexcept override
    {
        stopped = true;
    }

    bool WaitForShutdown() noexcept override
    {
        waitedForShutdown = true;
        return true;
    }

    std::function<ProfilerStackCapture::CaptureDeadline()> cohortDeadline;

    std::function<void()> onCapture;
    std::function<void()> onReport;
    bool                  ready             = true;
    int                   suspendCalls      = 0;
    int                   resumeCalls       = 0;
    int                   reportCalls       = 0;
    int                   captureCalls      = 0;
    bool                  resumed           = false;
    bool                  terminalFaulted   = false;
    bool                  stopped           = false;
    bool                  waitedForShutdown = false;
};

class BlockingShutdownStackWalker final : public IStackWalker
{
public:
    HRESULT CaptureStacks(const std::unordered_set<ThreadID>&, StackCaptureRequest*) override
    {
        return S_OK;
    }

    HRESULT ResolveNativeSymbolName(UINT_PTR, trace::WSTRING&) override
    {
        return S_FALSE;
    }

    void RequestShutdown() noexcept override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopped_ = true;
        cv_.notify_all();
    }

    bool WaitForShutdown() noexcept override
    {
        std::unique_lock<std::mutex> lock(mutex_);
        waiting_ = true;
        cv_.notify_all();
        cv_.wait(lock, [this] { return released_; });
        return true;
    }

    bool WaitUntilShutdownWaitBegins()
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, std::chrono::seconds(1), [this] { return waiting_; });
    }

    void Release()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        released_ = true;
        cv_.notify_all();
    }

    bool Stopped() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return stopped_;
    }

private:
    mutable std::mutex      mutex_;
    std::condition_variable cv_;
    bool                    stopped_  = false;
    bool                    waiting_  = false;
    bool                    released_ = false;
};

#if defined(_WIN32)
class BlockingProfilerApi final : public ProfilerStackCapture::IProfilerApi
{
public:
    explicit BlockingProfilerApi(const HRESULT initializeResult = S_OK) : initializeResult_(initializeResult) {}

    HRESULT InitializeCurrentThread() override
    {
        initializeCalls_++;
        return initializeResult_;
    }

    HRESULT DoStackSnapshot(ThreadID, StackSnapshotCallback, DWORD, void*, BYTE*, ULONG) override
    {
        std::unique_lock<std::mutex> lock(mutex_);
        probeStarted_ = true;
        cv_.notify_all();
        cv_.wait(lock, [this] { return released_; });
        return E_ABORT;
    }

    HRESULT GetThreadInfo(ThreadID, DWORD*) override
    {
        return E_NOTIMPL;
    }

    HRESULT GetFunctionFromIP(LPCBYTE, FunctionID*) override
    {
        return E_NOTIMPL;
    }

    void WaitUntilProbeStarts()
    {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [this] { return probeStarted_; });
    }

    void Release()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        released_ = true;
        cv_.notify_all();
    }

    int InitializeCalls() const
    {
        return initializeCalls_;
    }

private:
    std::mutex              mutex_;
    std::condition_variable cv_;
    bool                    probeStarted_     = false;
    bool                    released_         = false;
    int                     initializeCalls_  = 0;
    HRESULT                 initializeResult_ = S_OK;
};

enum class HandleEvent
{
    OpenTarget,
    OpenCanary,
    OpenProbe,
    SuspendTarget,
    SuspendCanary,
    GetContextTarget,
    GetContextCanary,
    ResumeTarget,
    ResumeCanary,
    CloseTargetStarted,
    CloseTarget,
    CloseCanaryStarted,
    CloseCanary,
    CloseProbeStarted,
    CloseProbe,
    SuspendRuntime,
    ResumeRuntime,
    SeedlessDss,
    Capture
};

// Models a CloseHandle hook that owns a process-wide mutex while parked.
class CloseHandleFence final
{
public:
    ~CloseHandleFence()
    {
        ReleaseOwner();
        if (owner_.joinable())
        {
            owner_.join();
        }
    }

    bool ParkOwner()
    {
        if (owner_.joinable())
        {
            owner_.join();
        }
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            parked_         = false;
            released_       = false;
            closeAttempted_ = false;
        }
        owner_ = std::thread(
            [this]
            {
                std::unique_lock<std::mutex> fenceLock(fenceMutex_);
                std::unique_lock<std::mutex> stateLock(stateMutex_);
                parked_ = true;
                stateCv_.notify_all();
                stateCv_.wait(stateLock, [this] { return released_; });
            });

        std::unique_lock<std::mutex> lock(stateMutex_);
        return stateCv_.wait_for(lock, std::chrono::seconds(1), [this] { return parked_; });
    }

    void ReleaseOwner()
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        released_ = true;
        stateCv_.notify_all();
    }

    void PassThrough()
    {
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            closeAttempted_ = true;
            stateCv_.notify_all();
        }
        std::lock_guard<std::mutex> lock(fenceMutex_);
    }

    bool WaitForCloseAttempt(std::chrono::milliseconds timeout = std::chrono::seconds(1))
    {
        std::unique_lock<std::mutex> lock(stateMutex_);
        return stateCv_.wait_for(lock, timeout, [this] { return closeAttempted_; });
    }

private:
    std::mutex              fenceMutex_;
    std::mutex              stateMutex_;
    std::condition_variable stateCv_;
    std::thread             owner_;
    bool                    parked_         = false;
    bool                    released_       = false;
    bool                    closeAttempted_ = false;
};

// Records handle-close ordering and flags target-handle closes made while a
// target thread is suspended. The CloseHandle probe itself intentionally runs
// while a target or the runtime is suspended.
class CloseHandleTestApi final : public ProfilerStackCapture::IProfilerApi
{
public:
    CloseHandleTestApi()
    {
        instance_ = this;
    }

    ~CloseHandleTestApi() override
    {
        instance_ = nullptr;
    }

    ProfilerStackCapture::ThreadOperations Operations() const
    {
        return {Open, LastError, Close, Suspend, Resume, GetContext, Wait, FindModule, ReadEnvironment};
    }

    std::vector<HandleEvent> Events()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return events;
    }

    void SetCallerThread()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        callerThreadId_ = ::GetCurrentThreadId();
    }

    HRESULT InitializeCurrentThread() override
    {
        return S_OK;
    }

    HRESULT GetThreadInfo(ThreadID threadId, DWORD* osId) override
    {
        *osId = static_cast<DWORD>(threadId);
        return S_OK;
    }

    HRESULT GetFunctionFromIP(LPCBYTE, FunctionID* function) override
    {
        *function = 1;
        return S_OK;
    }

    HRESULT DoStackSnapshot(
        ThreadID threadId, StackSnapshotCallback callback, DWORD, void* clientData, BYTE* context, ULONG) override
    {
        if (threadId == CanaryId)
        {
            return callback(1, 1, 0, 0, nullptr, clientData) == S_FALSE ? CORPROF_E_STACKSNAPSHOT_ABORTED : E_FAIL;
        }
        if (context == nullptr && runtimeSuspended_)
        {
            RecordEvent(HandleEvent::SeedlessDss);
            if (threadId == seedlessSuccessId)
            {
                return callback(1, 1, 0, 0, nullptr, clientData);
            }
            if (seedlessSuccesses > 0)
            {
                --seedlessSuccesses;
                return callback(1, 1, 0, 0, nullptr, clientData);
            }
            return E_FAIL; // Force the .NET native fallback.
        }
        RecordEvent(HandleEvent::Capture);
        if (throwOnCapture)
        {
            throw std::runtime_error("Test capture exception");
        }
        if (onTargetCapture)
        {
            onTargetCapture(threadId);
        }
        return captureResult;
    }

    HRESULT SuspendRuntime() override
    {
        Record(HandleEvent::SuspendRuntime, runtimeSuspended_, true);
        if (fenceOnRuntimeSuspend != nullptr)
        {
            fenceParked = fenceOnRuntimeSuspend->ParkOwner();
        }
        return S_OK;
    }

    HRESULT ResumeRuntime() override
    {
        if (fenceOnRuntimeResume != nullptr)
        {
            fenceOnRuntimeResume->PassThrough();
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            events.push_back(HandleEvent::ResumeRuntime);
            if (SUCCEEDED(resumeRuntimeResult))
            {
                runtimeSuspended_ = false;
            }
        }
        if (SUCCEEDED(resumeRuntimeResult) && fenceOnRuntimeSuspend != nullptr)
        {
            fenceOnRuntimeSuspend->ReleaseOwner();
        }
        return resumeRuntimeResult;
    }

    static constexpr DWORD        CanaryId = 100;
    std::vector<HandleEvent>      events;
    int                           closeCalls                = 0;
    int                           closeWhileThreadSuspended = 0;
    int                           closesOnCaller            = 0;
    int                           seedlessSuccesses         = 0;
    ThreadID                      seedlessSuccessId         = 0;
    std::function<void(ThreadID)> onTargetCapture;
    CloseHandleFence*             fenceOnRuntimeSuspend      = nullptr;
    CloseHandleFence*             fenceOnRuntimeResume       = nullptr;
    CloseHandleFence*             fenceOnTargetSuspend       = nullptr;
    CloseHandleFence*             fenceOnCanarySuspend       = nullptr;
    CloseHandleFence*             fenceOnAnyProbe            = nullptr;
    CloseHandleFence*             fenceOnActualClose         = nullptr;
    CloseHandleFence*             fenceOnCanaryClose         = nullptr;
    CloseHandleFence*             fenceOnContext             = nullptr;
    DWORD                         contextFenceId             = 0;
    BOOL                          actualCloseResult          = TRUE;
    BOOL                          probeCloseResult           = TRUE;
    DWORD                         exitedBeforeSuspendId      = 0;
    DWORD                         exitOnSuspendId            = 0;
    DWORD                         exitOnContextId            = 0;
    size_t                        failCloseProbeNumber       = 0;
    DWORD                         openFailureId              = 0;
    DWORD                         openFailureError           = ERROR_ACCESS_DENIED;
    DWORD                         contextFailureId           = 0;
    bool                          failProbeOpen              = false;
    bool                          fenceParked                = false;
    bool                          throwOnCapture             = false;
    HRESULT                       captureResult              = S_OK;
    HRESULT                       resumeRuntimeResult        = S_OK;
    DWORD                         targetResumeResult         = 1;
    DWORD                         canaryResumeResult         = 1;
    DWORD                         targetSuspendPreviousCount = 0;
    DWORD                         canarySuspendPreviousCount = 0;
    bool                          picoLoaded                 = true;
    size_t                        moduleLookups              = 0;
    size_t                        environmentLookups         = 0;

    std::unordered_map<std::wstring, std::wstring> environmentVariables{{WStr("WEBSITE_RUN_FROM_PACKAGE"), WStr("1")}};
#if defined(_M_AMD64)
    HANDLE realCloseMutex = nullptr;
#endif

private:
    static HMODULE WINAPI FindModule(LPCWSTR library)
    {
        ++instance_->moduleLookups;
        const std::wstring_view name(library);
        if (name == WStr("picohelper.dll") && instance_->picoLoaded)
            return reinterpret_cast<HMODULE>(2);
        return nullptr;
    }

    static DWORD WINAPI ReadEnvironment(LPCWSTR name, LPWSTR buffer, DWORD size)
    {
        auto& api = *instance_;
        ++api.environmentLookups;
        const auto entry = api.environmentVariables.find(name);
        if (entry == api.environmentVariables.end() || entry->second.empty())
            return 0;
        const auto& value = entry->second;
        if (size <= value.size())
            return static_cast<DWORD>(value.size() + 1);
        std::copy_n(value.c_str(), value.size() + 1, buffer);
        return static_cast<DWORD>(value.size());
    }

    void RecordEvent(HandleEvent event)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        events.push_back(event);
    }

    void Record(HandleEvent event, bool& suspended, bool value)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        events.push_back(event);
        suspended = value;
    }

    static HANDLE WINAPI Open(DWORD access, BOOL, DWORD id)
    {
        auto&                       api = *instance_;
        std::lock_guard<std::mutex> lock(api.mutex_);
        if (access == THREAD_QUERY_INFORMATION && id == ::GetCurrentThreadId())
        {
            api.events.push_back(HandleEvent::OpenProbe);
            return api.failProbeOpen ? nullptr : reinterpret_cast<HANDLE>(ProbeId);
        }
        api.events.push_back(id == CanaryId ? HandleEvent::OpenCanary : HandleEvent::OpenTarget);
        if (id == api.openFailureId)
        {
            api.lastError_ = api.openFailureError;
            return nullptr;
        }
        return reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(id));
    }

    static DWORD WINAPI LastError()
    {
        auto&                       api = *instance_;
        std::lock_guard<std::mutex> lock(api.mutex_);
        return api.lastError_;
    }

    static BOOL WINAPI Close(HANDLE handle)
    {
        auto&      api = *instance_;
        const auto id  = reinterpret_cast<ULONG_PTR>(handle);
        if (id == ProbeId)
        {
            api.RecordEvent(HandleEvent::CloseProbeStarted);
#if defined(_M_AMD64)
            if (api.realCloseMutex != nullptr)
            {
                const DWORD result = ::WaitForSingleObjectEx(api.realCloseMutex, 3000, FALSE);
                if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED)
                    return FALSE;
                ::ReleaseMutex(api.realCloseMutex);
                api.RecordEvent(HandleEvent::CloseProbe);
                return TRUE;
            }
#endif
            CloseHandleFence* fence = nullptr;
            {
                std::lock_guard<std::mutex> lock(api.mutex_);
                const size_t                probeNumber = ++api.closeProbeCount_;
                if (api.failCloseProbeNumber != 0)
                {
                    fence = probeNumber == api.failCloseProbeNumber ? api.fenceOnAnyProbe : nullptr;
                }
                else
                {
                    fence = api.targetSuspended_ && api.fenceOnTargetSuspend != nullptr     ? api.fenceOnTargetSuspend
                            : api.canarySuspended_ && api.fenceOnCanarySuspend != nullptr   ? api.fenceOnCanarySuspend
                            : api.runtimeSuspended_ && api.fenceOnRuntimeSuspend != nullptr ? api.fenceOnRuntimeSuspend
                                                                                            : api.fenceOnAnyProbe;
                }
            }
            if (fence != nullptr)
            {
                fence->PassThrough();
            }
            api.RecordEvent(HandleEvent::CloseProbe);
            return api.probeCloseResult;
        }
        api.RecordEvent(id == CanaryId ? HandleEvent::CloseCanaryStarted : HandleEvent::CloseTargetStarted);
        if (api.fenceOnTargetSuspend != nullptr)
        {
            api.fenceOnTargetSuspend->PassThrough();
        }
        if (api.fenceOnCanarySuspend != nullptr)
        {
            api.fenceOnCanarySuspend->PassThrough();
        }
        auto* actualFence =
            id == CanaryId && api.fenceOnCanaryClose != nullptr ? api.fenceOnCanaryClose : api.fenceOnActualClose;
        if (actualFence != nullptr)
            actualFence->PassThrough();
        std::lock_guard<std::mutex> lock(api.mutex_);
        ++api.closeCalls;
        if (::GetCurrentThreadId() == api.callerThreadId_)
            ++api.closesOnCaller;
        if (api.targetSuspended_ || api.canarySuspended_)
        {
            ++api.closeWhileThreadSuspended;
        }
        api.events.push_back(id == CanaryId ? HandleEvent::CloseCanary : HandleEvent::CloseTarget);
        return api.actualCloseResult;
    }

    static DWORD WINAPI Suspend(HANDLE handle)
    {
        auto&       api    = *instance_;
        const bool  canary = reinterpret_cast<ULONG_PTR>(handle) == CanaryId;
        const DWORD id     = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(handle));
        if (id == api.exitOnSuspendId)
        {
            {
                std::lock_guard<std::mutex> lock(api.mutex_);
                api.exitedId_ = id;
                api.events.push_back(HandleEvent::SuspendTarget);
            }
            return static_cast<DWORD>(-1);
        }
        api.Record(canary ? HandleEvent::SuspendCanary : HandleEvent::SuspendTarget,
                   canary ? api.canarySuspended_ : api.targetSuspended_, true);
        if (!canary && api.fenceOnTargetSuspend != nullptr)
        {
            api.fenceParked = api.fenceOnTargetSuspend->ParkOwner();
        }
        if (canary && api.fenceOnCanarySuspend != nullptr)
        {
            api.fenceParked = api.fenceOnCanarySuspend->ParkOwner();
        }
        return canary ? api.canarySuspendPreviousCount : api.targetSuspendPreviousCount;
    }

    static DWORD WINAPI Resume(HANDLE handle)
    {
        auto&       api                     = *instance_;
        const bool  canary                  = reinterpret_cast<ULONG_PTR>(handle) == CanaryId;
        const DWORD result                  = canary ? api.canaryResumeResult : api.targetResumeResult;
        const bool  resumedCaptureIncrement = result != static_cast<DWORD>(-1);
        {
            std::lock_guard<std::mutex> lock(api.mutex_);
            api.events.push_back(canary ? HandleEvent::ResumeCanary : HandleEvent::ResumeTarget);
            if (resumedCaptureIncrement)
            {
                (canary ? api.canarySuspended_ : api.targetSuspended_) = false;
            }
        }
        if (!canary && resumedCaptureIncrement && api.fenceOnTargetSuspend != nullptr)
        {
            api.fenceOnTargetSuspend->ReleaseOwner();
        }
        if (canary && resumedCaptureIncrement && api.fenceOnCanarySuspend != nullptr)
        {
            api.fenceOnCanarySuspend->ReleaseOwner();
        }
        return result;
    }

    static BOOL WINAPI GetContext(HANDLE handle, LPCONTEXT context)
    {
        auto&      api = *instance_;
        const auto id  = reinterpret_cast<ULONG_PTR>(handle);
        api.RecordEvent(id == CanaryId ? HandleEvent::GetContextCanary : HandleEvent::GetContextTarget);
        if (api.fenceOnContext != nullptr && (api.contextFenceId == 0 || api.contextFenceId == id))
            api.fenceOnContext->PassThrough();
        if (id == api.exitOnContextId)
        {
            std::lock_guard<std::mutex> lock(api.mutex_);
            api.exitedId_                                                  = static_cast<DWORD>(id);
            (id == CanaryId ? api.canarySuspended_ : api.targetSuspended_) = false;
            return FALSE;
        }
        if (id == api.contextFailureId)
        {
            return FALSE;
        }
#if defined(_M_AMD64)
        context->Rip = 0x12345678;
#else
        (void)context;
#endif
        return TRUE;
    }

    static DWORD WINAPI Wait(HANDLE handle, DWORD)
    {
        auto&                       api = *instance_;
        const auto                  id  = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(handle));
        std::lock_guard<std::mutex> lock(api.mutex_);
        if (id == api.exitedBeforeSuspendId || id == api.exitedId_)
        {
            return WAIT_OBJECT_0;
        }
        return WAIT_TIMEOUT;
    }

    static constexpr ULONG_PTR        ProbeId         = static_cast<ULONG_PTR>(-2);
    DWORD                             callerThreadId_ = ::GetCurrentThreadId();
    inline static CloseHandleTestApi* instance_       = nullptr;
    std::mutex                        mutex_;
    bool                              runtimeSuspended_ = false;
    bool                              targetSuspended_  = false;
    bool                              canarySuspended_  = false;
    DWORD                             exitedId_         = 0;
    DWORD                             lastError_        = ERROR_SUCCESS;
    size_t                            closeProbeCount_  = 0;
};

size_t FindEventIndex(const std::vector<HandleEvent>& events, HandleEvent expected, size_t occurrence = 0)
{
    for (size_t index = 0; index < events.size(); ++index)
    {
        if (events[index] == expected && occurrence-- == 0)
        {
            return index;
        }
    }
    return events.size();
}

#endif

} // namespace

TEST(ContinuousProfilerCaptureTest, PauseFinishesTheAdmittedCohortForPublication)
{
    ClrAllocationSamplingSessionProvider allocationSessions(nullptr);
    ContinuousProfiler                   profiler(allocationSessions);
    TwoFrameStackWalker                  walker(&profiler, MidCaptureAction::Pause);
    profiler.SetStackWalker(&walker);
    profiler.StageThreadSamplingConfiguration(1000, 0);
    ThreadStacksBuffer stacks;

    EXPECT_TRUE(CaptureFunctionIdentifiersForThreads(&profiler, nullptr, {1, 2}, stacks));

    EXPECT_EQ(4, walker.deliveredFrames);
    ASSERT_EQ(2u, stacks.Stacks().size());
    EXPECT_EQ(2u, stacks.Stacks().at(1).size());
    EXPECT_EQ(2u, stacks.Stacks().at(2).size());
}

TEST(ContinuousProfilerCaptureTest, ShutdownAbortsAtAFrameBoundaryAndDiscardsTheCohort)
{
    ClrAllocationSamplingSessionProvider allocationSessions(nullptr);
    ContinuousProfiler                   profiler(allocationSessions);
    TwoFrameStackWalker                  walker(&profiler, MidCaptureAction::Shutdown);
    profiler.SetStackWalker(&walker);
    ThreadStacksBuffer stacks;

    EXPECT_FALSE(CaptureFunctionIdentifiersForThreads(&profiler, nullptr, {1}, stacks));

    EXPECT_EQ(2, walker.deliveredFrames);
    EXPECT_TRUE(walker.stopped);
    EXPECT_TRUE(stacks.Stacks().empty());
}

TEST(ContinuousProfilerCaptureTest, ShutdownWaitsForTheStackWalkerWorker)
{
    ClrAllocationSamplingSessionProvider allocationSessions(nullptr);
    ContinuousProfiler                   profiler(allocationSessions);
    BlockingShutdownStackWalker          walker;
    profiler.SetStackWalker(&walker);

    auto shutdown = std::async(std::launch::async, [&profiler] { profiler.Shutdown(); });
    ASSERT_TRUE(walker.WaitUntilShutdownWaitBegins());

    EXPECT_TRUE(walker.Stopped());
    EXPECT_EQ(std::future_status::timeout, shutdown.wait_for(std::chrono::milliseconds(20)));

    walker.Release();
    ASSERT_EQ(std::future_status::ready, shutdown.wait_for(std::chrono::seconds(1)));
    shutdown.get();
}

TEST(ContinuousProfilerCaptureTest, ConcurrentShutdownWaitsForTheTeardownOwner)
{
    ClrAllocationSamplingSessionProvider allocationSessions(nullptr);
    ContinuousProfiler                   profiler(allocationSessions);
    BlockingShutdownStackWalker          walker;
    profiler.SetStackWalker(&walker);

    auto firstShutdown = std::async(std::launch::async, [&profiler] { profiler.Shutdown(); });
    ASSERT_TRUE(walker.WaitUntilShutdownWaitBegins());

    auto secondShutdown = std::async(std::launch::async, [&profiler] { profiler.Shutdown(); });
    EXPECT_EQ(std::future_status::timeout, secondShutdown.wait_for(std::chrono::milliseconds(20)));

    walker.Release();
    ASSERT_EQ(std::future_status::ready, firstShutdown.wait_for(std::chrono::seconds(1)));
    ASSERT_EQ(std::future_status::ready, secondShutdown.wait_for(std::chrono::seconds(1)));
    firstShutdown.get();
    secondShutdown.get();
}

TEST(ContinuousProfilerCaptureTest, RuntimeAbortResultDiscardsThePartialAllocationStack)
{
    ClrAllocationSamplingSessionProvider allocationSessions(nullptr);
    ContinuousProfiler                   profiler(allocationSessions);
    std::vector<FunctionIdentifier>      stack{FunctionIdentifier::Native(1)};

    EXPECT_FALSE(FinalizeAllocationStackCapture(profiler.GetShutdownToken(), CORPROF_E_STACKSNAPSHOT_ABORTED, stack));
    EXPECT_TRUE(stack.empty());
}

TEST(ContinuousProfilerCaptureTest, ShutdownTokenDiscardsAnAllocationStackCapturedDuringShutdown)
{
    ClrAllocationSamplingSessionProvider allocationSessions(nullptr);
    ContinuousProfiler                   profiler(allocationSessions);
    std::vector<FunctionIdentifier>      stack{FunctionIdentifier::Native(1)};

    profiler.Shutdown();

    EXPECT_FALSE(FinalizeAllocationStackCapture(profiler.GetShutdownToken(), S_OK, stack));
    EXPECT_TRUE(stack.empty());
}

TEST(StackCapturerTest, FrameCancellationStopsTheThreadCohortAndResumesTheRuntime)
{
    auto  runtime    = std::make_unique<CallbackRuntimeCapture>();
    auto* runtimePtr = runtime.get();
    auto  capturer   = ProfilerStackCapture::CreateStackCapturer(nullptr, std::move(runtime));
    ProfilerStackCapture::StackSnapshotCallbackContext context{[](ProfilerStackCapture::StackSnapshotCallbackContext*)
                                                               { return S_FALSE; }};

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_EQ(1, runtimePtr->captureCalls);
    EXPECT_TRUE(runtimePtr->resumed);
    capturer->RequestShutdown();
    EXPECT_TRUE(runtimePtr->stopped);
}

TEST(StackCapturerTest, ExpiredCohortBudgetSkipsCaptureAndResumesRuntimeExactlyOnce)
{
    auto  runtime               = std::make_unique<CallbackRuntimeCapture>();
    auto* observed              = runtime.get();
    bool  deadlineBeforeSuspend = false;
    observed->cohortDeadline    = [&]
    {
        deadlineBeforeSuspend = observed->suspendCalls == 0;
        // Stand in for suspension exhausting the allowance, without sleeping.
        return std::chrono::steady_clock::now() - std::chrono::milliseconds(1);
    };
    auto capturer        = ProfilerStackCapture::CreateStackCapturer(nullptr, std::move(runtime));
    int  deliveredFrames = 0;
    ProfilerStackCapture::StackSnapshotCallbackContext context{[&](ProfilerStackCapture::StackSnapshotCallbackContext*)
                                                               {
                                                                   ++deliveredFrames;
                                                                   return S_OK;
                                                               }};

    EXPECT_EQ(S_OK, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_TRUE(deadlineBeforeSuspend);
    EXPECT_EQ(1, observed->suspendCalls);
    EXPECT_EQ(0, observed->captureCalls);
    EXPECT_EQ(0, deliveredFrames);
    EXPECT_EQ(1, observed->resumeCalls);
    EXPECT_FALSE(context.cancellationRequested);
    EXPECT_FALSE(observed->stopped);
}

TEST(StackCapturerTest, ReportsAfterCohortResumeAndAfterLateWorkerFailure)
{
    auto  runtime      = std::make_unique<CallbackRuntimeCapture>();
    auto* observed     = runtime.get();
    auto  capturer     = ProfilerStackCapture::CreateStackCapturer(nullptr, std::move(runtime));
    observed->onReport = [&]
    {
        EXPECT_EQ(1, observed->resumeCalls);
        EXPECT_TRUE(observed->resumed);
    };
    ProfilerStackCapture::StackSnapshotCallbackContext context{[](ProfilerStackCapture::StackSnapshotCallbackContext*)
                                                               { return S_OK; }};

    EXPECT_EQ(S_OK, capturer->CaptureStacks({1}, &context));
    EXPECT_EQ(1, observed->reportCalls);

    // The worker can fail after the capture callback context is no longer used.
    observed->terminalFaulted = true;
    observed->ready           = false;
    EXPECT_FALSE(capturer->WaitForCaptureReady());
    EXPECT_EQ(2, observed->reportCalls);
    capturer->RequestShutdown();
    EXPECT_FALSE(capturer->WaitForCaptureReady());
    EXPECT_EQ(3, observed->reportCalls);
    EXPECT_TRUE(capturer->WaitForShutdown());
    EXPECT_EQ(4, observed->reportCalls);
}

TEST(StackCapturerTest, NativeFrameCancellationIsRecordedByTheSharedCallbackContext)
{
    ProfilerStackCapture::StackSnapshotCallbackContext context{[](ProfilerStackCapture::StackSnapshotCallbackContext*)
                                                               { return S_FALSE; }};
    context.frame.isUnmanagedFrame = true;

    EXPECT_EQ(S_FALSE, context.InvokeCallback());
    EXPECT_TRUE(context.cancellationRequested);
}

TEST(StackCapturerTest, FrameCallbackExceptionReturnsCancellation)
{
#if defined(MACOS) && defined(ARM64)
    GTEST_SKIP() << "The macOS ARM64 runner aborts while unwinding this deliberate throw.";
#else
    ProfilerStackCapture::StackSnapshotCallbackContext context{
        [](ProfilerStackCapture::StackSnapshotCallbackContext*) -> HRESULT
        { throw std::runtime_error("Test frame callback exception"); }};

    EXPECT_EQ(S_FALSE, ProfilerStackCapture::StackSnapshotCallbackDefault(0, 0, 0, 0, nullptr, &context));
    EXPECT_TRUE(context.cancellationRequested);
#endif
}

TEST(StackCapturerTest, ReadinessTracksRuntimeCaptureDependency)
{
    auto  runtime    = std::make_unique<CallbackRuntimeCapture>();
    auto* runtimePtr = runtime.get();
    auto  capturer   = ProfilerStackCapture::CreateStackCapturer(nullptr, std::move(runtime));

    ASSERT_NE(nullptr, capturer);
    EXPECT_TRUE(capturer->IsReady());

    runtimePtr->ready = false;
    EXPECT_FALSE(capturer->IsReady());
}

TEST(StackCapturerTest, RequestShutdownClosesFutureCaptureAdmission)
{
    auto  runtime    = std::make_unique<CallbackRuntimeCapture>();
    auto* runtimePtr = runtime.get();
    auto  capturer   = ProfilerStackCapture::CreateStackCapturer(nullptr, std::move(runtime));
    ProfilerStackCapture::StackSnapshotCallbackContext context{[](ProfilerStackCapture::StackSnapshotCallbackContext*)
                                                               { return S_OK; }};

    capturer->RequestShutdown();

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1}, &context));
    EXPECT_EQ(0, runtimePtr->captureCalls);
    EXPECT_TRUE(runtimePtr->stopped);
    capturer->WaitForShutdown();
    EXPECT_TRUE(runtimePtr->waitedForShutdown);
}

TEST(StackCapturerTest, TerminalCaptureFaultRequestsWorkerStopWithoutJoining)
{
    auto  runtime    = std::make_unique<CallbackRuntimeCapture>();
    auto* runtimePtr = runtime.get();
    auto  capturer   = ProfilerStackCapture::CreateStackCapturer(nullptr, std::move(runtime));
    ProfilerStackCapture::StackSnapshotCallbackContext context{[](ProfilerStackCapture::StackSnapshotCallbackContext*)
                                                               { return S_OK; }};
    runtimePtr->onCapture = [runtimePtr]() { runtimePtr->terminalFaulted = true; };

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1}, &context));
    EXPECT_TRUE(context.cancellationRequested);
    EXPECT_TRUE(runtimePtr->resumed);
    EXPECT_TRUE(runtimePtr->stopped);
    EXPECT_FALSE(runtimePtr->waitedForShutdown);
}

TEST(StackCapturerTest, RequestShutdownDuringCapturePreventsTheNextThread)
{
    auto  runtime    = std::make_unique<CallbackRuntimeCapture>();
    auto* runtimePtr = runtime.get();
    auto  capturer   = ProfilerStackCapture::CreateStackCapturer(nullptr, std::move(runtime));
    ProfilerStackCapture::StackSnapshotCallbackContext context{[](ProfilerStackCapture::StackSnapshotCallbackContext*)
                                                               { return S_OK; }};
    runtimePtr->onCapture = [&capturer]() { capturer->RequestShutdown(); };

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_EQ(1, runtimePtr->captureCalls);
    EXPECT_TRUE(runtimePtr->resumed);
}

#if defined(_WIN32)
namespace
{
using namespace ProfilerStackCapture;
using Event = HandleEvent;
using namespace std::chrono_literals;

std::unique_ptr<IStackCapturer> MakeNetFxCapturer(std::unique_ptr<CloseHandleTestApi> api,
                                                  std::chrono::milliseconds           budget = 500ms)
{
    NetFxCaptureOptions options;
    options.probeTimeout     = budget;
    options.threadOperations = api->Operations();
    auto    runtime          = std::make_unique<NetFxRuntimeCapture>(api.get(), options);
    wchar_t name[]           = WStr("OpenTelemetry Profiler Canary Thread");
    runtime->OnThreadNameChanged(api->CanaryId, ARRAYSIZE(name) - 1, name);
    runtime->OnThreadAssignedToOSThread(api->CanaryId, api->CanaryId);
    return CreateStackCapturer(std::move(api), std::move(runtime));
}

#if defined(_M_AMD64)
std::unique_ptr<IStackCapturer> MakeClrCapturer(std::unique_ptr<CloseHandleTestApi> api,
                                                std::chrono::milliseconds           budget = 500ms)
{
    auto runtime = std::make_unique<ClrRuntimeCapture>(api.get(), budget, api->Operations());
    return CreateStackCapturer(std::move(api), std::move(runtime));
}
#endif
} // namespace

#if defined(_M_AMD64)
TEST(StackWalkGuardTest, CloseHandleProbeStartupGateUsesPicoAndPackageSettings)
{
    const struct
    {
        bool         pico;
        const WCHAR* useZip;
        const WCHAR* runFromZip;
        const WCHAR* runFromPackage;
        bool         enabled;
    } cases[] = {
        {false, nullptr, nullptr, WStr("1"), false},
        {true, nullptr, nullptr, nullptr, false},
        {true, nullptr, nullptr, WStr(""), false},
        {true, nullptr, nullptr, WStr("0"), false},
        {true, nullptr, nullptr, WStr("1"), true},
        {true, nullptr, nullptr, WStr("https://example.test/package.zip"), true},
        {true, WStr("1"), nullptr, nullptr, true},
        {true, nullptr, WStr("https://example.test/package.zip"), nullptr, true},
        {true, WStr("0"), nullptr, WStr("1"), false},
        {true, WStr("1"), nullptr, WStr("0"), true},
        {true, nullptr, WStr("0"), WStr("1"), false},
        {true, WStr(""), WStr(""), WStr("1"), true},
    };
    for (size_t index = 0; index < std::size(cases); ++index)
    {
        SCOPED_TRACE(index);
        const auto&        scenario = cases[index];
        CloseHandleTestApi api;
        api.picoLoaded = scenario.pico;
        api.environmentVariables.clear();
        if (scenario.useZip != nullptr)
            api.environmentVariables[WStr("WEBSITE_USE_ZIP")] = scenario.useZip;
        if (scenario.runFromZip != nullptr)
            api.environmentVariables[WStr("WEBSITE_RUN_FROM_ZIP")] = scenario.runFromZip;
        if (scenario.runFromPackage != nullptr)
            api.environmentVariables[WStr("WEBSITE_RUN_FROM_PACKAGE")] = scenario.runFromPackage;
        StackWalkGuard worker(&api, 1s, api.Operations());
        ASSERT_TRUE(worker.WaitForInitialization());
        EXPECT_EQ(scenario.enabled, worker.IsCloseHandleProbeEnabled());
        EXPECT_EQ(1, api.moduleLookups);
        EXPECT_EQ(scenario.pico, api.environmentLookups != 0);
    }
}

TEST(StackCaptureHandleOrderTest, CloseHandleProbeStartupGateIsCachedAcrossCohorts)
{
    for (const bool clr : {false, true})
    {
        for (const int mode : {0, 1, 2})
        {
            SCOPED_TRACE(clr);
            SCOPED_TRACE(mode);
            auto  api            = std::make_unique<CloseHandleTestApi>();
            auto* observed       = api.get();
            observed->picoLoaded = mode != 0;
            if (mode == 1)
                observed->environmentVariables.clear();
            auto capturer = clr ? MakeClrCapturer(std::move(api)) : MakeNetFxCapturer(std::move(api));
            ASSERT_TRUE(capturer->IsReady());
            const auto environmentLookups = observed->environmentLookups;

            StackSnapshotCallbackContext context{};
            ASSERT_EQ(S_OK, capturer->CaptureStacks({1}, &context));
            ASSERT_TRUE(capturer->WaitForCaptureReady());

            // Startup configuration is immutable for the capture service lifetime.
            // Mutating the mock inputs must not cause another platform lookup.
            observed->picoLoaded = mode == 0;
            if (mode == 2)
                observed->environmentVariables.clear();
            else
                observed->environmentVariables[WStr("WEBSITE_RUN_FROM_PACKAGE")] = WStr("1");
            ASSERT_EQ(S_OK, capturer->CaptureStacks({1}, &context));
            ASSERT_TRUE(capturer->WaitForCaptureReady());
            const auto events = observed->Events();
            EXPECT_EQ(mode == 2 ? (clr ? 4 : 2) : 0, std::count(events.begin(), events.end(), Event::OpenProbe));
            EXPECT_EQ(2, std::count(events.begin(), events.end(), Event::GetContextTarget));
            EXPECT_EQ(2, std::count(events.begin(), events.end(), Event::Capture));
            EXPECT_EQ(2, std::count(events.begin(), events.end(), Event::CloseTarget));
            EXPECT_EQ(mode == 2 ? 0 : (clr ? 2 : 4), observed->closesOnCaller);
            EXPECT_EQ(1, observed->moduleLookups);
            EXPECT_EQ(environmentLookups, observed->environmentLookups);
        }
    }
}

TEST(StackWalkGuardTest, CloseProbeTimeoutResumesTargetWhileRealMutexIsHeld)
{
    // Keep the real mutex held until the sampler has left its suspension scope.
    const std::unique_ptr<void, decltype(&::CloseHandle)> mutex(::CreateMutexW(nullptr, TRUE, nullptr), ::CloseHandle);
    ASSERT_NE(nullptr, mutex.get());
    CloseHandleTestApi api;
    api.realCloseMutex        = mutex.get();
    const auto     operations = api.Operations();
    StackWalkGuard worker(&api, 250ms, operations);
    ASSERT_TRUE(worker.WaitForInitialization());
    ASSERT_TRUE(worker.BeginCohort());

    {
        RequestGuard request(worker);
        ASSERT_TRUE(request);
        HANDLE target = nullptr;
        ASSERT_EQ(S_OK, request.Open(1, target));
        ThreadSuspensionGuard suspension(target, operations, request.SuspensionState());
        ASSERT_TRUE(suspension);
        CONTEXT context{};
        ASSERT_TRUE(worker.PostThreadPreparation(request.BorrowHandles(), context, (CaptureDeadline::max)()));
        EXPECT_EQ(StackWalkGuard::ProbeResult::CloseHandleProbeTimeout, worker.AwaitProbeResult());
    }

    worker.EndCohort();
    const auto blocked = api.Events();
    EXPECT_EQ(1, std::count(blocked.begin(), blocked.end(), Event::GetContextTarget));
    EXPECT_LT(FindEventIndex(blocked, Event::CloseProbeStarted), FindEventIndex(blocked, Event::ResumeTarget));
    EXPECT_LT(FindEventIndex(blocked, Event::ResumeTarget), blocked.size());
    EXPECT_EQ(blocked.size(), FindEventIndex(blocked, Event::CloseProbe));
    EXPECT_NE(FALSE, ::ReleaseMutex(mutex.get()));
    ASSERT_TRUE(worker.WaitForCaptureReady());
    const auto events = api.Events();
    EXPECT_EQ(1, std::count(events.begin(), events.end(), Event::CloseProbe));
    EXPECT_EQ(1, std::count(events.begin(), events.end(), Event::CloseTarget));
}

#endif

TEST(StackCaptureHandleOrderTest, NetFxConfirmsBothThreadsThenClosesOnWorkerAfterResume)
{
    for (const HRESULT outcome : {S_OK, E_FAIL})
    {
        SCOPED_TRACE(outcome);
        auto  api               = std::make_unique<CloseHandleTestApi>();
        auto* observed          = api.get();
        observed->captureResult = outcome;
        auto capturer           = MakeNetFxCapturer(std::move(api));
        ASSERT_TRUE(capturer->IsReady());
        StackSnapshotCallbackContext context{};

        EXPECT_EQ(outcome, capturer->CaptureStacks({1}, &context));
        ASSERT_TRUE(capturer->WaitForCaptureReady());

        const std::vector<Event> expected{Event::OpenTarget,       Event::OpenCanary,
                                          Event::SuspendTarget,    Event::SuspendCanary,
                                          Event::GetContextTarget, Event::GetContextCanary,
#if defined(_M_AMD64)
                                          Event::OpenProbe,        Event::CloseProbeStarted,
                                          Event::CloseProbe,
#endif
                                          Event::Capture,          Event::ResumeCanary,
                                          Event::ResumeTarget,     Event::CloseCanaryStarted,
                                          Event::CloseCanary,      Event::CloseTargetStarted,
                                          Event::CloseTarget};
        EXPECT_EQ(expected, observed->Events());
        EXPECT_EQ(0, observed->closesOnCaller);
        EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    }
}

TEST(StackCaptureHandleOrderTest, NetFxShutdownWhileClosingCanaryLeavesTargetOpen)
{
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    auto  api                    = std::make_unique<CloseHandleTestApi>();
    auto* observed               = api.get();
    observed->fenceOnCanaryClose = &fence;
    auto capturer                = MakeNetFxCapturer(std::move(api));
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    auto       capture = std::async(std::launch::async,
                                    [&]
                                    {
                                  observed->SetCallerThread();
                                  return capturer->CaptureStacks({1}, &context);
                                    });
    const bool entered = fence.WaitForCloseAttempt();
    const auto status  = capture.wait_for(1s);
    const auto blocked = observed->Events();
    auto       stop    = std::async(std::launch::async, [&] { capturer->RequestShutdown(); });
    const auto stopped = stop.wait_for(1s);
    fence.ReleaseOwner();

    ASSERT_TRUE(entered);
    ASSERT_EQ(std::future_status::ready, stopped);
    stop.get();
    ASSERT_EQ(std::future_status::ready, status);
    EXPECT_EQ(S_OK, capture.get());
    EXPECT_FALSE(context.cancellationRequested);
    const auto canaryCloseStarted = FindEventIndex(blocked, Event::CloseCanaryStarted);
    ASSERT_LT(canaryCloseStarted, blocked.size());
    EXPECT_LT(FindEventIndex(blocked, Event::ResumeCanary), canaryCloseStarted);
    EXPECT_LT(FindEventIndex(blocked, Event::ResumeTarget), canaryCloseStarted);
    EXPECT_EQ(blocked.size(), FindEventIndex(blocked, Event::CloseCanary));
    ASSERT_TRUE(capturer->WaitForShutdown());

    const auto events = observed->Events();
    EXPECT_EQ(1, std::count(events.begin(), events.end(), Event::CloseCanary));
    EXPECT_EQ(0, std::count(events.begin(), events.end(), Event::CloseTargetStarted));
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    EXPECT_EQ(0, observed->closesOnCaller);
}

TEST(StackCaptureHandleOrderTest, NetFxPartialOpenClosesOnlyTheOpenedHandle)
{
    auto  api               = std::make_unique<CloseHandleTestApi>();
    auto* observed          = api.get();
    observed->openFailureId = observed->CanaryId;
    auto capturer           = MakeNetFxCapturer(std::move(api));
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    EXPECT_EQ(E_FAIL, capturer->CaptureStacks({1}, &context));
    ASSERT_TRUE(capturer->WaitForCaptureReady());
    const std::vector<Event> expected{Event::OpenTarget, Event::OpenCanary, Event::CloseTargetStarted,
                                      Event::CloseTarget};
    EXPECT_EQ(expected, observed->Events());
    EXPECT_EQ(0, observed->closesOnCaller);
}

TEST(StackCaptureHandleOrderTest, NetFxSkipsExitedTargetsAtOpenSuspendAndContext)
{
    for (const int stage : {0, 1, 2})
    {
        SCOPED_TRACE(stage);
        const std::unordered_set<ThreadID> threads{1, 2, 3};
        const auto                         exited   = static_cast<DWORD>(*std::next(threads.begin()));
        auto                               api      = std::make_unique<CloseHandleTestApi>();
        auto*                              observed = api.get();
        if (stage == 0)
        {
            observed->openFailureId    = exited;
            observed->openFailureError = ERROR_INVALID_PARAMETER;
        }
        else if (stage == 1)
        {
            observed->exitOnSuspendId = exited;
        }
        else
        {
            observed->exitOnContextId = exited;
        }
        auto capturer = MakeNetFxCapturer(std::move(api));
        ASSERT_TRUE(capturer->IsReady());
        StackSnapshotCallbackContext context{};

        EXPECT_EQ(S_OK, capturer->CaptureStacks(threads, &context));
        EXPECT_FALSE(context.cancellationRequested);
        EXPECT_FALSE(context.endCohortRequested);
        ASSERT_TRUE(capturer->WaitForCaptureReady());

        const auto events = observed->Events();
        EXPECT_EQ(2, std::count(events.begin(), events.end(), Event::Capture));
        EXPECT_EQ(0, observed->closesOnCaller);
        EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    }
}

TEST(StackCaptureHandleOrderTest, NetFxWithPicoDrainsEachPairBeforeSuspendingTheNextTarget)
{
    auto  api      = std::make_unique<CloseHandleTestApi>();
    auto* observed = api.get();
    auto  capturer = MakeNetFxCapturer(std::move(api), 1s);
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_OK, capturer->CaptureStacks({1, 2, 3, 4, 5}, &context));
    EXPECT_FALSE(context.endCohortRequested);
    EXPECT_FALSE(context.cancellationRequested);
    ASSERT_TRUE(capturer->WaitForCaptureReady());

    const auto events = observed->Events();
    EXPECT_EQ(5, std::count(events.begin(), events.end(), Event::OpenTarget));
    EXPECT_EQ(5, std::count(events.begin(), events.end(), Event::Capture));
    EXPECT_EQ(10, observed->closeCalls);
    EXPECT_EQ(0, observed->closesOnCaller);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    for (size_t target = 0; target < 4; ++target)
    {
        EXPECT_LT(FindEventIndex(events, Event::ResumeTarget, target),
                  FindEventIndex(events, Event::CloseCanaryStarted, target));
        EXPECT_LT(FindEventIndex(events, Event::CloseTarget, target),
                  FindEventIndex(events, Event::SuspendTarget, target + 1));
    }
}

TEST(StackCaptureHandleOrderTest, NetFxBlockedCleanupEndsCohortBeforeSuspendingAnotherTarget)
{
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    auto  api                    = std::make_unique<CloseHandleTestApi>();
    auto* observed               = api.get();
    observed->fenceOnCanaryClose = &fence;
    auto capturer                = MakeNetFxCapturer(std::move(api), 250ms);
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    auto       capture = std::async(std::launch::async, [&] { return capturer->CaptureStacks({1, 2}, &context); });
    const bool entered = fence.WaitForCloseAttempt();
    const auto status  = capture.wait_for(1s);
    const auto blocked = observed->Events();
    fence.ReleaseOwner();

    ASSERT_TRUE(entered);
    ASSERT_EQ(std::future_status::ready, status);
    EXPECT_EQ(S_OK, capture.get());
    EXPECT_TRUE(context.endCohortRequested);
    EXPECT_FALSE(context.cancellationRequested);
    EXPECT_EQ(1, std::count(blocked.begin(), blocked.end(), Event::SuspendTarget));
    EXPECT_EQ(1, std::count(blocked.begin(), blocked.end(), Event::Capture));
    EXPECT_LT(FindEventIndex(blocked, Event::ResumeTarget), FindEventIndex(blocked, Event::CloseCanaryStarted));
    EXPECT_EQ(blocked.size(), FindEventIndex(blocked, Event::CloseTargetStarted));
    ASSERT_TRUE(capturer->WaitForCaptureReady());
    EXPECT_EQ(2, observed->closeCalls);
}

TEST(StackCaptureHandleOrderTest, NetFxContinuesAfterSecondCloseUnblocksBeforeDeadline)
{
    CloseHandleFence targetClose;
    CloseHandleFence canaryClose;
    ASSERT_TRUE(targetClose.ParkOwner());
    auto  api                    = std::make_unique<CloseHandleTestApi>();
    auto* observed               = api.get();
    observed->fenceOnActualClose = &targetClose;
    observed->fenceOnCanaryClose = &canaryClose;
    auto capturer                = MakeNetFxCapturer(std::move(api), 2s);
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    auto       capture = std::async(std::launch::async,
                                    [&]
                                    {
                                  observed->SetCallerThread();
                                  return capturer->CaptureStacks({1, 2}, &context);
                                    });
    const bool entered = targetClose.WaitForCloseAttempt();
    const auto waiting = capture.wait_for(50ms);
    const auto blocked = observed->Events();
    targetClose.ReleaseOwner();

    ASSERT_TRUE(entered);
    EXPECT_EQ(std::future_status::timeout, waiting);
    ASSERT_EQ(std::future_status::ready, capture.wait_for(1s));
    EXPECT_EQ(S_OK, capture.get());
    EXPECT_FALSE(context.endCohortRequested);
    EXPECT_FALSE(context.cancellationRequested);
    EXPECT_LT(FindEventIndex(blocked, Event::CloseCanary), FindEventIndex(blocked, Event::CloseTargetStarted));
    EXPECT_EQ(blocked.size(), FindEventIndex(blocked, Event::CloseTarget));
    EXPECT_EQ(1, std::count(blocked.begin(), blocked.end(), Event::OpenTarget));
    EXPECT_EQ(1, std::count(blocked.begin(), blocked.end(), Event::SuspendTarget));

    ASSERT_TRUE(capturer->WaitForCaptureReady());
    const auto events = observed->Events();
    EXPECT_EQ(2, std::count(events.begin(), events.end(), Event::Capture));
    EXPECT_LT(FindEventIndex(events, Event::CloseTarget), FindEventIndex(events, Event::SuspendTarget, 1));
    EXPECT_EQ(4, observed->closeCalls);
    EXPECT_EQ(0, observed->closesOnCaller);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
}

TEST(StackCaptureHandleOrderTest, NetFxWithoutPicoClosesAfterEachResumeAndKeepsSampling)
{
    auto  api            = std::make_unique<CloseHandleTestApi>();
    auto* observed       = api.get();
    observed->picoLoaded = false;
    auto capturer        = MakeNetFxCapturer(std::move(api), 1s);
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_OK, capturer->CaptureStacks({1, 2, 3, 4, 5}, &context));
    EXPECT_FALSE(context.endCohortRequested);
    EXPECT_FALSE(context.cancellationRequested);
    ASSERT_TRUE(capturer->WaitForCaptureReady());

    const auto events = observed->Events();
    EXPECT_EQ(5, std::count(events.begin(), events.end(), Event::Capture));
    EXPECT_EQ(10, observed->closesOnCaller);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    EXPECT_LT(FindEventIndex(events, Event::ResumeTarget), FindEventIndex(events, Event::CloseCanary));
    EXPECT_LT(FindEventIndex(events, Event::CloseTarget), FindEventIndex(events, Event::SuspendTarget, 1));
}

TEST(StackCaptureHandleOrderTest, NetFxCanaryContextTimeoutResumesBothBeforeWorkerReturns)
{
    for (const bool resumeFails : {false, true})
    {
        SCOPED_TRACE(resumeFails);
        CloseHandleFence fence;
        ASSERT_TRUE(fence.ParkOwner());
        auto  api                = std::make_unique<CloseHandleTestApi>();
        auto* observed           = api.get();
        observed->picoLoaded     = false;
        observed->fenceOnContext = &fence;
        observed->contextFenceId = observed->CanaryId;
        if (resumeFails)
            observed->canaryResumeResult = static_cast<DWORD>(-1);
        auto capturer = MakeNetFxCapturer(std::move(api), 100ms);
        ASSERT_TRUE(capturer->IsReady());
        StackSnapshotCallbackContext context{};

        auto       capture = std::async(std::launch::async,
                                        [&]
                                        {
                                      observed->SetCallerThread();
                                      return capturer->CaptureStacks({1}, &context);
                                        });
        const bool entered = fence.WaitForCloseAttempt();
        const auto status  = capture.wait_for(1s);
        const auto blocked = observed->Events();
        fence.ReleaseOwner();

        ASSERT_TRUE(entered);
        ASSERT_EQ(std::future_status::ready, status);
        EXPECT_EQ(resumeFails ? S_FALSE : S_OK, capture.get());
        EXPECT_EQ(resumeFails, context.cancellationRequested);
        EXPECT_LT(FindEventIndex(blocked, Event::ResumeCanary), FindEventIndex(blocked, Event::ResumeTarget));
        EXPECT_EQ(blocked.size(), FindEventIndex(blocked, Event::CloseTarget));

        if (resumeFails)
            EXPECT_FALSE(capturer->WaitForShutdown());
        else
            ASSERT_TRUE(capturer->WaitForCaptureReady());
        const auto events = observed->Events();
        EXPECT_EQ(0, std::count(events.begin(), events.end(), Event::OpenProbe));
        EXPECT_EQ(0, std::count(events.begin(), events.end(), Event::Capture));
        EXPECT_EQ(resumeFails ? 0 : 2, observed->closeCalls);
        EXPECT_EQ(0, observed->closesOnCaller);
    }
}

TEST(StackCaptureHandleOrderTest, NetFxCloseFailureStopsFutureCapture)
{
    for (const bool picoLoaded : {false, true})
    {
        SCOPED_TRACE(picoLoaded);
        auto  api                   = std::make_unique<CloseHandleTestApi>();
        auto* observed              = api.get();
        observed->picoLoaded        = picoLoaded;
        observed->actualCloseResult = FALSE;
        auto capturer               = MakeNetFxCapturer(std::move(api));
        ASSERT_TRUE(capturer->IsReady());
        StackSnapshotCallbackContext context{};

        capturer->CaptureStacks({1}, &context);
        EXPECT_FALSE(capturer->WaitForCaptureReady());
        const auto events = observed->Events();
        EXPECT_EQ(S_FALSE, capturer->CaptureStacks({2}, &context));
        EXPECT_EQ(events, observed->Events());
        EXPECT_EQ(1, observed->closeCalls);
        EXPECT_EQ(picoLoaded ? 0 : 1, observed->closesOnCaller);
    }
}

TEST(StackCaptureHandleOrderTest, NetFxCaptureExceptionResumesAndDiscardsCohort)
{
    auto  api                = std::make_unique<CloseHandleTestApi>();
    auto* observed           = api.get();
    observed->throwOnCapture = true;
    auto capturer            = MakeNetFxCapturer(std::move(api));
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_TRUE(context.cancellationRequested);
    ASSERT_TRUE(capturer->WaitForCaptureReady());
    const auto events = observed->Events();
    EXPECT_EQ(1, std::count(events.begin(), events.end(), Event::Capture));
    EXPECT_EQ(2, observed->closeCalls);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
}

#if defined(_M_AMD64)
TEST(StackCaptureHandleOrderTest, NetFxCloseProbeTimeoutEndsCohortBeforeCleanup)
{
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    auto  api                      = std::make_unique<CloseHandleTestApi>();
    auto* observed                 = api.get();
    observed->failCloseProbeNumber = 2;
    observed->fenceOnAnyProbe      = &fence;
    auto capturer                  = MakeNetFxCapturer(std::move(api), 250ms);
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    auto       capture = std::async(std::launch::async, [&] { return capturer->CaptureStacks({1, 2, 3}, &context); });
    const bool entered = fence.WaitForCloseAttempt();
    const auto status  = capture.wait_for(1s);
    const auto blocked = observed->Events();
    fence.ReleaseOwner();

    ASSERT_TRUE(entered);
    ASSERT_EQ(std::future_status::ready, status);
    EXPECT_EQ(S_OK, capture.get());
    EXPECT_TRUE(context.endCohortRequested);
    EXPECT_FALSE(context.cancellationRequested);
    EXPECT_EQ(2, std::count(blocked.begin(), blocked.end(), Event::SuspendTarget));
    EXPECT_EQ(2, std::count(blocked.begin(), blocked.end(), Event::ResumeTarget));
    EXPECT_EQ(2, std::count(blocked.begin(), blocked.end(), Event::ResumeCanary));
    EXPECT_EQ(1, std::count(blocked.begin(), blocked.end(), Event::Capture));
    EXPECT_EQ(1, std::count(blocked.begin(), blocked.end(), Event::CloseTarget));
    EXPECT_LT(FindEventIndex(blocked, Event::CloseTarget), FindEventIndex(blocked, Event::SuspendTarget, 1));
    ASSERT_TRUE(capturer->WaitForCaptureReady());
    EXPECT_EQ(4, observed->closeCalls);
}

TEST(StackCaptureHandleOrderTest, ClrAlwaysProbesRuntimeAndFallbackAndResumesOnlyOnce)
{
    for (const DWORD resumeResult : {0u, 1u, 2u})
    {
        SCOPED_TRACE(resumeResult);
        auto  api                    = std::make_unique<CloseHandleTestApi>();
        auto* observed               = api.get();
        observed->targetResumeResult = resumeResult;
        auto capturer                = MakeClrCapturer(std::move(api));
        ASSERT_TRUE(capturer->IsReady());
        StackSnapshotCallbackContext context{};

        EXPECT_EQ(S_OK, capturer->CaptureStacks({1}, &context));
        EXPECT_FALSE(context.cancellationRequested);
        ASSERT_TRUE(capturer->WaitForCaptureReady());

        const auto events = observed->Events();
        EXPECT_EQ(2, std::count(events.begin(), events.end(), Event::OpenProbe));
        EXPECT_LT(FindEventIndex(events, Event::SuspendRuntime), FindEventIndex(events, Event::OpenProbe));
        EXPECT_LT(FindEventIndex(events, Event::GetContextTarget), FindEventIndex(events, Event::OpenProbe, 1));
        EXPECT_EQ(1, std::count(events.begin(), events.end(), Event::ResumeTarget));
        EXPECT_LT(FindEventIndex(events, Event::ResumeTarget), FindEventIndex(events, Event::ResumeRuntime));
        EXPECT_LT(FindEventIndex(events, Event::ResumeTarget), FindEventIndex(events, Event::CloseTarget));
        EXPECT_EQ(0, observed->closesOnCaller);
    }
}

TEST(StackCaptureHandleOrderTest, ClrRuntimeProbeTimeoutUnwindsCohortGuard)
{
    CloseHandleFence fence;
    auto             api            = std::make_unique<CloseHandleTestApi>();
    auto*            observed       = api.get();
    observed->fenceOnRuntimeSuspend = &fence;
    auto capturer                   = MakeClrCapturer(std::move(api), 100ms);
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    auto       capture = std::async(std::launch::async, [&] { return capturer->CaptureStacks({1}, &context); });
    const auto status  = capture.wait_for(1s);
    if (status != std::future_status::ready)
        fence.ReleaseOwner();
    ASSERT_EQ(std::future_status::ready, status);
    EXPECT_EQ(E_FAIL, capture.get());
    ASSERT_TRUE(capturer->WaitForCaptureReady());
    const auto events = observed->Events();
    EXPECT_LT(FindEventIndex(events, Event::CloseProbeStarted), FindEventIndex(events, Event::ResumeRuntime));
    EXPECT_LT(FindEventIndex(events, Event::ResumeRuntime), FindEventIndex(events, Event::CloseProbe));
    EXPECT_EQ(events.size(), FindEventIndex(events, Event::SeedlessDss));
}

TEST(StackCaptureHandleOrderTest, ClrFallbackTimeoutEndsCohortAndKeepsEarlierFrames)
{
    CloseHandleFence fence;
    auto             api           = std::make_unique<CloseHandleTestApi>();
    auto*            observed      = api.get();
    observed->seedlessSuccesses    = 1;
    observed->fenceOnTargetSuspend = &fence;
    auto capturer                  = MakeClrCapturer(std::move(api), 100ms);
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};
    unsigned                     frames = 0;
    context.callback                    = [&](StackSnapshotCallbackContext*)
    {
        ++frames;
        return S_OK;
    };

    auto       capture = std::async(std::launch::async, [&] { return capturer->CaptureStacks({1, 2, 3}, &context); });
    const auto status  = capture.wait_for(1s);
    if (status != std::future_status::ready)
        fence.ReleaseOwner();
    ASSERT_EQ(std::future_status::ready, status);
    EXPECT_EQ(S_OK, capture.get());
    EXPECT_EQ(1u, frames);
    EXPECT_TRUE(context.endCohortRequested);
    EXPECT_FALSE(context.cancellationRequested);
    ASSERT_TRUE(capturer->WaitForCaptureReady());

    const auto events = observed->Events();
    EXPECT_EQ(2, std::count(events.begin(), events.end(), Event::SeedlessDss));
    EXPECT_EQ(1, std::count(events.begin(), events.end(), Event::OpenTarget));
    EXPECT_LT(FindEventIndex(events, Event::ResumeTarget), FindEventIndex(events, Event::ResumeRuntime));
    EXPECT_EQ(1, observed->closeCalls);
}

TEST(StackCaptureHandleOrderTest, ClrWithoutPicoDefersTimedOutFallbackCloseUntilRuntimeResumes)
{
    CloseHandleFence contextRead;
    CloseHandleFence runtimeResume;
    CloseHandleFence targetClose;
    ASSERT_TRUE(contextRead.ParkOwner());
    ASSERT_TRUE(runtimeResume.ParkOwner());
    auto  api                      = std::make_unique<CloseHandleTestApi>();
    auto* observed                 = api.get();
    observed->picoLoaded           = false;
    observed->fenceOnContext       = &contextRead;
    observed->fenceOnRuntimeResume = &runtimeResume;
    observed->fenceOnActualClose   = &targetClose;
    auto capturer                  = MakeClrCapturer(std::move(api), 100ms);
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    auto       capture         = std::async(std::launch::async,
                                            [&]
                                            {
                                  observed->SetCallerThread();
                                  return capturer->CaptureStacks({1}, &context);
                                            });
    const bool readingContext  = contextRead.WaitForCloseAttempt();
    const bool resumingRuntime = runtimeResume.WaitForCloseAttempt();
    const auto blocked         = observed->Events();
    contextRead.ReleaseOwner();
    const bool closedEarly = targetClose.WaitForCloseAttempt(50ms);
    runtimeResume.ReleaseOwner();

    ASSERT_TRUE(readingContext);
    ASSERT_TRUE(resumingRuntime);
    EXPECT_FALSE(closedEarly);
    ASSERT_EQ(std::future_status::ready, capture.wait_for(1s));
    EXPECT_EQ(S_OK, capture.get());
    EXPECT_TRUE(context.endCohortRequested);
    EXPECT_FALSE(context.cancellationRequested);
    EXPECT_LT(FindEventIndex(blocked, Event::GetContextTarget), FindEventIndex(blocked, Event::ResumeTarget));
    EXPECT_EQ(blocked.size(), FindEventIndex(blocked, Event::CloseTargetStarted));

    ASSERT_TRUE(capturer->WaitForCaptureReady());
    const auto events = observed->Events();
    EXPECT_EQ(0, std::count(events.begin(), events.end(), Event::OpenProbe));
    EXPECT_LT(FindEventIndex(events, Event::ResumeTarget), FindEventIndex(events, Event::ResumeRuntime));
    EXPECT_LT(FindEventIndex(events, Event::ResumeRuntime), FindEventIndex(events, Event::CloseTargetStarted));
    EXPECT_EQ(1, observed->closeCalls);
    EXPECT_EQ(0, observed->closesOnCaller);
}

TEST(StackCaptureHandleOrderTest, ClrFinishesBothFallbacksBeforeWorkerCloseCanBlock)
{
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    auto  api                    = std::make_unique<CloseHandleTestApi>();
    auto* observed               = api.get();
    observed->targetResumeResult = 2;
    observed->fenceOnActualClose = &fence;
    auto capturer                = MakeClrCapturer(std::move(api));
    ASSERT_TRUE(capturer->IsReady());
    StackSnapshotCallbackContext context{};

    auto       capture = std::async(std::launch::async,
                                    [&]
                                    {
                                  observed->SetCallerThread();
                                  return capturer->CaptureStacks({1, 2}, &context);
                                    });
    const bool entered = fence.WaitForCloseAttempt();
    const auto status  = capture.wait_for(1s);
    const auto blocked = observed->Events();
    fence.ReleaseOwner();

    ASSERT_TRUE(entered);
    ASSERT_EQ(std::future_status::ready, status);
    EXPECT_EQ(S_OK, capture.get());
    EXPECT_FALSE(context.endCohortRequested);
    EXPECT_FALSE(context.cancellationRequested);
    EXPECT_EQ(2, std::count(blocked.begin(), blocked.end(), Event::OpenTarget));
    EXPECT_EQ(2, std::count(blocked.begin(), blocked.end(), Event::Capture));
    EXPECT_LT(FindEventIndex(blocked, Event::ResumeTarget, 1), FindEventIndex(blocked, Event::ResumeRuntime));
    EXPECT_EQ(blocked.size(), FindEventIndex(blocked, Event::CloseTarget));
    ASSERT_TRUE(capturer->WaitForCaptureReady());
    EXPECT_EQ(2, observed->closeCalls);
    EXPECT_EQ(0, observed->closesOnCaller);
}

TEST(StackCaptureHandleOrderTest, ClrContinuesPastFullCleanupQueueForBothSamplingStreams)
{
    const std::unordered_set<ThreadID> threads{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    const std::vector<ThreadID>        order(threads.begin(), threads.end());
    const std::vector<ThreadID>        firstEight(order.begin(), order.begin() + 8);
    std::vector<ThreadID>              captured;
    captured.reserve(threads.size());

    auto  api                   = std::make_unique<CloseHandleTestApi>();
    auto* observed              = api.get();
    observed->seedlessSuccessId = order.back();
    observed->onTargetCapture   = [&](ThreadID thread) { captured.push_back(thread); };
    auto capturer               = MakeClrCapturer(std::move(api), 1s);
    ASSERT_TRUE(capturer->IsReady());

    const auto capture = [&](SamplingType samplingType)
    {
        captured.clear();
        StackSnapshotCallbackContext context{};
        context.callback = [&](StackSnapshotCallbackContext* sample)
        {
            captured.push_back(sample->frame.threadId);
            return S_OK;
        };
        EXPECT_EQ(S_OK, capturer->CaptureStacks(threads, &context, samplingType));
        EXPECT_TRUE(context.endCohortRequested);
        EXPECT_FALSE(context.cancellationRequested);
        EXPECT_TRUE(capturer->WaitForCaptureReady());
    };

    capture(SamplingType::Continuous);
    EXPECT_EQ(firstEight, captured);
    EXPECT_EQ(8, observed->closeCalls);
    capture(SamplingType::SelectedThreads);
    EXPECT_EQ(firstEight, captured);
    EXPECT_EQ(16, observed->closeCalls);

    capture(SamplingType::Continuous);
    ASSERT_GE(captured.size(), 2u);
    EXPECT_EQ(order[8], captured[0]);
    EXPECT_EQ(order[9], captured[1]);
    EXPECT_EQ(24, observed->closeCalls);
    capture(SamplingType::SelectedThreads);
    ASSERT_GE(captured.size(), 2u);
    EXPECT_EQ(order[8], captured[0]);
    EXPECT_EQ(order[9], captured[1]);
    EXPECT_EQ(32, observed->closeCalls);
    EXPECT_EQ(0, observed->closesOnCaller);
}

TEST(StackCaptureHandleOrderTest, ClrCursorSurvivesDeferredThreadExitAndWrapsAfterThreadSetShrinks)
{
    for (const auto samplingType : {SamplingType::Continuous, SamplingType::SelectedThreads})
    {
        SCOPED_TRACE(static_cast<int>(samplingType));
        std::unordered_set<ThreadID> threads{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
        const std::vector<ThreadID>  order(threads.begin(), threads.end());
        std::vector<ThreadID>        captured;
        auto                         api = std::make_unique<CloseHandleTestApi>();
        api->onTargetCapture             = [&](ThreadID thread) { captured.push_back(thread); };
        auto capturer                    = MakeClrCapturer(std::move(api), 1s);
        ASSERT_TRUE(capturer->IsReady());

        const auto capture = [&]
        {
            captured.clear();
            StackSnapshotCallbackContext context{};
            EXPECT_EQ(S_OK, capturer->CaptureStacks(threads, &context, samplingType));
            EXPECT_FALSE(context.cancellationRequested);
            EXPECT_TRUE(capturer->WaitForCaptureReady());
        };

        capture();
        EXPECT_EQ((std::vector<ThreadID>(order.begin(), order.begin() + 8)), captured);

        // The ninth thread was deferred. Its exit must not restart at the prefix.
        threads.erase(order[8]);
        capture();
        EXPECT_EQ((std::vector<ThreadID>{order[9], order[10], order[11], order[0], order[1], order[2], order[3],
                                         order[4]}),
                  captured);

        // The next position is five. An empty tick preserves it, then a smaller
        // cohort wraps it to position two without depending on a surviving ID.
        threads.clear();
        capture();
        EXPECT_TRUE(captured.empty());
        threads = {order[0], order[1], order[2]};
        const std::vector<ThreadID> smallerOrder(threads.begin(), threads.end());
        capture();
        EXPECT_EQ((std::vector<ThreadID>{smallerOrder[2], smallerOrder[0], smallerOrder[1]}), captured);
    }
}

TEST(StackCaptureHandleOrderTest, ClrResumeFailureStopsCapture)
{
    for (const bool runtimeFailure : {false, true})
    {
        SCOPED_TRACE(runtimeFailure);
        auto  api      = std::make_unique<CloseHandleTestApi>();
        auto* observed = api.get();
        if (runtimeFailure)
            observed->resumeRuntimeResult = E_FAIL;
        else
            observed->targetResumeResult = static_cast<DWORD>(-1);
        auto capturer = MakeClrCapturer(std::move(api));
        ASSERT_TRUE(capturer->IsReady());
        StackSnapshotCallbackContext context{};

        EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1}, &context));
        EXPECT_TRUE(context.cancellationRequested);
        EXPECT_FALSE(capturer->WaitForShutdown());
        const auto events = observed->Events();
        EXPECT_LT(FindEventIndex(events, Event::ResumeTarget), FindEventIndex(events, Event::ResumeRuntime));
        EXPECT_EQ(events.size(), FindEventIndex(events, Event::CloseTarget));
        EXPECT_EQ(S_FALSE, capturer->CaptureStacks({2}, &context));
        EXPECT_EQ(events, observed->Events());
    }
}
#endif

TEST(StackWalkGuardTest, RequestShutdownWakesAwaitBeforeTheProbeWorkerFinishes)
{
    BlockingProfilerApi                  profilerApi;
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(5));

    ASSERT_TRUE(guard.WaitForInitialization());
    ASSERT_TRUE(guard.PostDssProbe(1));
    auto verdict = std::async(std::launch::async, [&] { return guard.AwaitProbeResult(); });
    profilerApi.WaitUntilProbeStarts();

    guard.RequestShutdown();
    const auto stopReleasedWaiter = verdict.wait_for(std::chrono::seconds(1));
    profilerApi.Release();

    ASSERT_EQ(std::future_status::ready, stopReleasedWaiter);
    EXPECT_EQ(ProfilerStackCapture::StackWalkGuard::ProbeResult::Stopping, verdict.get());
}

TEST(StackWalkGuardTest, ShutdownWaitsForInFlightClrProbeEvenAfterFailedResume)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    for (const bool resumeFailed : {false, true})
    {
        SCOPED_TRACE(resumeFailed);
        BlockingProfilerApi profilerApi;
        auto                guard = std::make_unique<Guard>(&profilerApi, std::chrono::seconds(5));

        ASSERT_TRUE(guard->WaitForInitialization());
        ASSERT_TRUE(guard->PostDssProbe(1));
        profilerApi.WaitUntilProbeStarts();

        if (resumeFailed)
            guard->StopAfterResumeFailure();
        else
            guard->RequestShutdown();

        auto* retained = guard.get();
        auto  shutdown = std::async(std::launch::async, [&guard] { return Guard::WaitForShutdown(guard, 0); });
        EXPECT_EQ(std::future_status::timeout, shutdown.wait_for(std::chrono::milliseconds(20)));

        profilerApi.Release();
        ASSERT_EQ(std::future_status::ready, shutdown.wait_for(std::chrono::seconds(1)));
        EXPECT_EQ(!resumeFailed, shutdown.get());
        EXPECT_EQ(resumeFailed, guard == nullptr);
        if (!guard)
            guard.reset(retained);
    }
}

TEST(RequestGuardTest, WorkerCloseIsReleasedOnlyAfterExceptionUnwindsTheSuspension)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    CloseHandleTestApi api;
    Guard              worker(&api, 1s, api.Operations());
    ASSERT_TRUE(worker.WaitForInitialization());
    ASSERT_TRUE(worker.BeginCohort());
    try
    {
        RequestGuard request(worker);
        ASSERT_TRUE(request);
        HANDLE handle = nullptr;
        ASSERT_EQ(S_OK, request.Open(1, handle));
        const auto            operations = api.Operations();
        ThreadSuspensionGuard suspension(handle, operations, request.SuspensionState());
        ASSERT_TRUE(suspension);
        throw std::runtime_error("Test unwind");
    }
    catch (const std::runtime_error&)
    {
    }

    const auto pendingEvents = api.Events();
    EXPECT_EQ(pendingEvents.size(), FindEventIndex(pendingEvents, Event::CloseTarget));
    worker.EndCohort();
    ASSERT_TRUE(worker.WaitForCaptureReady());
    const auto events = api.Events();
    EXPECT_LT(FindEventIndex(events, Event::ResumeTarget), FindEventIndex(events, Event::CloseTarget));
    EXPECT_EQ(0, api.closesOnCaller);
    EXPECT_EQ(0, api.closeWhileThreadSuspended);
}

TEST(StackWalkGuardTest, ProbeDiagnosticWaitsForUnwindAndSurvivesLateSuccess)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    using Peer  = ProfilerStackCapture::StackWalkGuardTestPeer;
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    CloseHandleTestApi api;
    api.fenceOnContext = &fence;
    Guard worker(&api, 100ms, api.Operations());
    ASSERT_TRUE(worker.WaitForInitialization());
    ASSERT_TRUE(worker.BeginCohort());
    Peer::Diagnostic diagnostic;
    {
        RequestGuard request(worker);
        HANDLE       handle = nullptr;
        ASSERT_TRUE(request);
        ASSERT_EQ(S_OK, request.Open(1, handle));
        const auto            operations = api.Operations();
        ThreadSuspensionGuard target(handle, operations, request.SuspensionState());
        ASSERT_TRUE(target);
        CONTEXT context{};
        ASSERT_TRUE(worker.PostThreadPreparation(request.BorrowHandles(), context, (CaptureDeadline::max)()));
        const bool entered = fence.WaitForCloseAttempt();
        if (!entered)
            fence.ReleaseOwner();
        EXPECT_TRUE(entered);
        EXPECT_EQ(Guard::ProbeResult::ContextTimeout, worker.AwaitProbeResult());
        worker.SetDiagnosticThread(42, 1);
        EXPECT_FALSE(Peer::TakeDiagnostic(worker, diagnostic));
    }
    // The target has resumed, but the outer runtime scope has not ended.
    EXPECT_FALSE(Peer::TakeDiagnostic(worker, diagnostic));
    worker.EndCohort();
    fence.ReleaseOwner();
    EXPECT_TRUE(worker.WaitForCaptureReady());

    EXPECT_TRUE(Peer::TakeDiagnostic(worker, diagnostic));
    EXPECT_EQ(Peer::DiagnosticReason::ProbeFailure, diagnostic.reason);
    EXPECT_EQ(Guard::ProbeResult::ContextTimeout, diagnostic.probe);
    EXPECT_EQ(42, diagnostic.managedThreadId);
    EXPECT_EQ(1, diagnostic.osThreadId);
    EXPECT_FALSE(Peer::TakeDiagnostic(worker, diagnostic));
}

TEST(StackWalkGuardTest, ExitedTargetIsQuietButOpenFailureIsDeferred)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    using Peer  = ProfilerStackCapture::StackWalkGuardTestPeer;
    for (const bool exited : {false, true})
    {
        SCOPED_TRACE(exited);
        CloseHandleTestApi api;
        api.openFailureId    = 1;
        api.openFailureError = exited ? ERROR_INVALID_PARAMETER : ERROR_ACCESS_DENIED;
        Guard worker(&api, 1s, api.Operations());
        ASSERT_TRUE(worker.WaitForInitialization());
        ASSERT_TRUE(worker.BeginCohort());
        Peer::Diagnostic diagnostic;
        {
            RequestGuard request(worker);
            HANDLE       handle = nullptr;
            ASSERT_TRUE(request);
            const auto status = request.Open(1, handle);
            EXPECT_EQ(exited ? S_FALSE : E_FAIL, status);
            worker.RecordThreadFailure(status, 42, 1);
            EXPECT_FALSE(Peer::TakeDiagnostic(worker, diagnostic));
        }
        worker.EndCohort();
        EXPECT_EQ(!exited, Peer::TakeDiagnostic(worker, diagnostic));
        if (!exited)
        {
            EXPECT_EQ(Peer::DiagnosticReason::ThreadAcquisitionFailed, diagnostic.reason);
            EXPECT_EQ(42, diagnostic.managedThreadId);
            EXPECT_EQ(1, diagnostic.osThreadId);
        }
    }
}

TEST(StackWalkGuardTest, LateCleanupFailureIsOwnedAndReportedOnce)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    using Peer  = ProfilerStackCapture::StackWalkGuardTestPeer;
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    CloseHandleTestApi api;
    api.fenceOnActualClose = &fence;
    api.actualCloseResult  = FALSE;
    Guard worker(&api, 1s, api.Operations());
    ASSERT_TRUE(worker.WaitForInitialization());
    ASSERT_TRUE(worker.BeginCohort());
    {
        RequestGuard request(worker);
        HANDLE       handle = nullptr;
        ASSERT_TRUE(request);
        ASSERT_EQ(S_OK, request.Open(1, handle));
    } // The request and its caller storage are gone before cleanup fails.
    worker.EndCohort();
    const bool       entered = fence.WaitForCloseAttempt();
    Peer::Diagnostic diagnostic;
    EXPECT_FALSE(Peer::TakeDiagnostic(worker, diagnostic));
    fence.ReleaseOwner();
    EXPECT_TRUE(entered);
    EXPECT_FALSE(worker.WaitForCaptureReady());
    EXPECT_TRUE(worker.HasFailed());
    EXPECT_TRUE(Peer::TakeDiagnostic(worker, diagnostic));
    EXPECT_EQ(Peer::DiagnosticReason::HandleCloseFailed, diagnostic.reason);
    EXPECT_FALSE(Peer::TakeDiagnostic(worker, diagnostic));
}

TEST(StackWalkGuardTest, UnconfirmedThreadOrRuntimeReleaseRetainsDiagnosticWithoutReporting)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    using Peer  = ProfilerStackCapture::StackWalkGuardTestPeer;
    for (const bool runtimeFailure : {false, true})
    {
        SCOPED_TRACE(runtimeFailure);
        CloseHandleTestApi api;
        api.targetResumeResult = static_cast<DWORD>(-1);
        Guard worker(&api, 1s, api.Operations());
        ASSERT_TRUE(worker.WaitForInitialization());
        ASSERT_TRUE(worker.BeginCohort());
        if (runtimeFailure)
            worker.StopAfterResumeFailure(E_ACCESSDENIED);
        else
        {
            RequestGuard request(worker);
            HANDLE       handle = nullptr;
            ASSERT_TRUE(request);
            ASSERT_EQ(S_OK, request.Open(1, handle));
            const auto            operations = api.Operations();
            ThreadSuspensionGuard target(handle, operations, request.SuspensionState());
            ASSERT_TRUE(target);
        }
        worker.EndCohort();
        worker.ReportPendingDiagnostic();
        Peer::Diagnostic diagnostic;
        EXPECT_FALSE(Peer::TakeDiagnostic(worker, diagnostic));
        const auto retained = Peer::PendingDiagnostic(worker);
        EXPECT_EQ(runtimeFailure ? Peer::DiagnosticReason::RuntimeResumeFailed
                                 : Peer::DiagnosticReason::ThreadResumeFailed,
                  retained.reason);
        if (runtimeFailure)
            EXPECT_EQ(E_ACCESSDENIED, retained.status);
    }
}

TEST(StackWalkGuardTest, ShutdownRetainsContextCallAfterSamplerReturns)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    CloseHandleTestApi api;
    api.fenceOnContext = &fence;
    auto worker        = std::make_unique<Guard>(&api, 100ms, api.Operations());
    ASSERT_TRUE(worker->WaitForInitialization());
    ASSERT_TRUE(worker->BeginCohort());
    auto sampler =
        std::async(std::launch::async,
                   [&]
                   {
                       RequestGuard request(*worker);
                       HANDLE       handle = nullptr;
                       if (!request || request.Open(1, handle) != S_OK)
                           return Guard::ProbeResult::Failed;
                       const auto            operations = api.Operations();
                       ThreadSuspensionGuard suspension(handle, operations, request.SuspensionState());
                       if (!suspension)
                           return Guard::ProbeResult::Failed;
                       CONTEXT context{};
                       return worker->PostThreadPreparation(request.BorrowHandles(), context, (CaptureDeadline::max)())
                                  ? worker->AwaitProbeResult()
                                  : Guard::ProbeResult::Failed;
                   });

    const bool entered       = fence.WaitForCloseAttempt();
    const auto samplerStatus = sampler.wait_for(1s);
    if (samplerStatus != std::future_status::ready)
        fence.ReleaseOwner();
    ASSERT_EQ(std::future_status::ready, samplerStatus);
    EXPECT_EQ(Guard::ProbeResult::ContextTimeout, sampler.get());

    auto* retained = worker.get();
    worker->RequestShutdown();
    auto       shutdown       = std::async(std::launch::async, [&] { return Guard::WaitForShutdown(worker, 25); });
    const auto shutdownStatus = shutdown.wait_for(1s);
    fence.ReleaseOwner();
    EXPECT_EQ(std::future_status::ready, shutdownStatus);
    const bool joined = shutdown.get();
    if (!worker)
        worker.reset(retained);
    worker->WaitForShutdown();

    EXPECT_TRUE(entered);
    EXPECT_FALSE(joined);
    const auto events = api.Events();
    EXPECT_EQ(1, std::count(events.begin(), events.end(), Event::ResumeTarget));
    EXPECT_EQ(0, std::count(events.begin(), events.end(), Event::OpenProbe));
    EXPECT_EQ(0, api.closeCalls);
}

TEST(StackWalkGuardTest, ShutdownRetainsWorkerBlockedClosingSecondHandle)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    CloseHandleFence targetFence;
    CloseHandleFence canaryFence;
    ASSERT_TRUE(targetFence.ParkOwner());
    CloseHandleTestApi api;
    api.fenceOnCanaryClose = &canaryFence;
    api.fenceOnActualClose = &targetFence;
    auto worker            = std::make_unique<Guard>(&api, 1s, api.Operations());
    ASSERT_TRUE(worker->WaitForInitialization());
    ASSERT_TRUE(worker->BeginCohort());
    {
        RequestGuard request(*worker, /*includeCanary=*/true);
        ASSERT_TRUE(request);
        HANDLE target = nullptr;
        HANDLE canary = nullptr;
        ASSERT_EQ(S_OK, request.Open(1, target));
        ASSERT_EQ(S_OK, request.Open(api.CanaryId, canary, true));
    }
    worker->EndCohort();

    const bool entered  = targetFence.WaitForCloseAttempt();
    auto*      retained = worker.get();
    worker->RequestShutdown();
    auto       shutdown       = std::async(std::launch::async, [&] { return Guard::WaitForShutdown(worker, 25); });
    const auto shutdownStatus = shutdown.wait_for(1s);
    targetFence.ReleaseOwner();
    EXPECT_EQ(std::future_status::ready, shutdownStatus);
    const bool joined = shutdown.get();
    if (!worker)
        worker.reset(retained);
    worker->WaitForShutdown();

    EXPECT_TRUE(entered);
    EXPECT_FALSE(joined);
    const auto events = api.Events();
    EXPECT_LT(FindEventIndex(events, Event::CloseCanary), FindEventIndex(events, Event::CloseTarget));
    EXPECT_EQ(2, api.closeCalls);
    EXPECT_EQ(0, api.closesOnCaller);
}

TEST(StackWalkGuardTest, ShutdownRetainsBlockedCloseHandleProbeAfterTimeout)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    CloseHandleTestApi api;
    api.fenceOnAnyProbe = &fence;
    auto guard          = std::make_unique<Guard>(&api, std::chrono::seconds(1), api.Operations());
    ASSERT_TRUE(guard->WaitForInitialization());
    ASSERT_TRUE(guard->PostCloseHandleProbe());
    if (!fence.WaitForCloseAttempt())
    {
        fence.ReleaseOwner();
        FAIL() << "CloseHandle probe did not enter the fence.";
    }
    auto* const retainedGuard = guard.get();
    guard->RequestShutdown();
    auto shutdown = std::async(std::launch::async, [&guard]() { return Guard::WaitForShutdown(guard, 25); });

    const auto status = shutdown.wait_for(std::chrono::seconds(1));
    fence.ReleaseOwner();
    EXPECT_EQ(std::future_status::ready, status);
    EXPECT_FALSE(shutdown.get());
    EXPECT_EQ(nullptr, guard);

    // Reclaim the process-lifetime guard in the test after releasing the hook.
    if (guard == nullptr)
        guard.reset(retainedGuard);
    guard->WaitForShutdown();
    EXPECT_FALSE(guard->IsIdle());
}

TEST(StackWalkGuardTest, TimedOutScheduledRequestIsNotRevivedByWorker)
{
    BlockingProfilerApi                  profilerApi;
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::milliseconds(0));
    ProfilerStackCapture::StackWalkGuardTestPeer::ParkWorker(guard);

    ASSERT_TRUE(guard.PostDssProbe());
    EXPECT_EQ(ProfilerStackCapture::StackWalkGuard::ProbeResult::Failed, guard.AwaitProbeResult());
    EXPECT_EQ(ProfilerStackCapture::StackWalkGuard::ProbeResult::Failed,
              ProfilerStackCapture::StackWalkGuardTestPeer::RunWorkerUntilIdle(guard));
}

TEST(StackWalkGuardTest, AbandonmentAfterClaimSkipsHeapGate)
{
    BlockingProfilerApi profilerApi;
    StackWalkGuard      guard(&profilerApi, 0ms);
    StackWalkGuardTestPeer::ParkWorker(guard);

    ASSERT_TRUE(guard.PostDssProbe());
    StackWalkGuardTestPeer::AbandonClaimedProbe(guard);
}

TEST(StackWalkGuardTest, FailedResumeRetainsPendingClosesAndWorkerHandle)
{
    CloseHandleTestApi api;
    auto               guard = std::make_unique<StackWalkGuard>(&api, 1s, api.Operations());
    ASSERT_TRUE(guard->WaitForInitialization());
    ASSERT_TRUE(guard->BeginCohort());

    HANDLE released = nullptr;
    for (const DWORD osThreadId : {1u, 2u})
    {
        if (osThreadId == 2)
            api.targetResumeResult = static_cast<DWORD>(-1);
        {
            RequestGuard request(*guard);
            ASSERT_TRUE(request);
            HANDLE handle = nullptr;
            ASSERT_EQ(S_OK, request.Open(osThreadId, handle));
            const auto            operations = api.Operations();
            ThreadSuspensionGuard suspension(handle, operations, request.SuspensionState());
            ASSERT_TRUE(suspension);
            if (osThreadId == 1)
                released = handle;
        }
        EXPECT_EQ(std::vector<HANDLE>{released}, StackWalkGuardTestPeer::PendingCloses(*guard));
    }
    guard->EndCohort();
    ASSERT_TRUE(guard->HasFailed());
    ASSERT_TRUE(StackWalkGuardTestPeer::WaitForWorkerExit(*guard));

    auto* retained = guard.get();
    EXPECT_FALSE(StackWalkGuard::WaitForShutdown(guard));
    EXPECT_EQ(nullptr, guard);
    if (!guard)
        guard.reset(retained);
    guard->WaitForShutdown(); // Test handles do not pass through the Pico hook.
    EXPECT_EQ(0, api.closeCalls);
}

TEST(StackWalkGuardTest, TimedOutUnclaimedCloseProbeLeavesActualClosePending)
{
    using namespace ProfilerStackCapture;
    CloseHandleTestApi api;
    const auto         operations = api.Operations();
    StackWalkGuard     worker(&api, std::chrono::milliseconds(0), operations);
    ASSERT_TRUE(worker.WaitForInitialization());
    StackWalkGuardTestPeer::ParkWorker(worker);
    ASSERT_TRUE(worker.BeginCohort());

    {
        RequestGuard request(worker);
        ASSERT_TRUE(request);
        HANDLE handle = nullptr;
        ASSERT_EQ(S_OK, request.Open(1, handle));
        ASSERT_TRUE(worker.PostCloseHandleProbe());
        EXPECT_EQ(StackWalkGuard::ProbeResult::Failed, worker.AwaitProbeResult());
    }
    worker.EndCohort();
    EXPECT_EQ(StackWalkGuard::ProbeResult::Failed, StackWalkGuardTestPeer::RunWorkerUntilIdle(worker));
    worker.RequestShutdown();
    worker.WaitForShutdown();

    EXPECT_EQ(0, std::count(api.events.begin(), api.events.end(), HandleEvent::OpenProbe));
    EXPECT_EQ(1, api.closeCalls);
}

TEST(StackWalkGuardTest, FailedDisposableCloseStopsCapture)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    for (const bool failProbeOpen : {false, true})
    {
        SCOPED_TRACE(failProbeOpen);
        CloseHandleTestApi api;
        api.failProbeOpen    = failProbeOpen;
        api.probeCloseResult = FALSE;
        Guard worker(&api, std::chrono::seconds(1), api.Operations());
        ASSERT_TRUE(worker.WaitForInitialization());
        ASSERT_TRUE(worker.PostCloseHandleProbe());
        EXPECT_EQ(failProbeOpen ? Guard::ProbeResult::Failed : Guard::ProbeResult::Stopping, worker.AwaitProbeResult());
        EXPECT_EQ(!failProbeOpen, worker.HasFailed());
        EXPECT_EQ(failProbeOpen, worker.WaitForCaptureReady());
    }
}

TEST(StackWalkGuardTest, InitializationFailureIsReportedAndRejectsProbes)
{
    BlockingProfilerApi                  profilerApi(E_FAIL);
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(1));

    EXPECT_FALSE(guard.WaitForInitialization());
    EXPECT_FALSE(guard.IsIdle());
    EXPECT_FALSE(guard.PostDssProbe());
}

#if defined(_M_AMD64)
TEST(StackWalkGuardTest, ShutdownWaitsForDynamicFunctionTableCallbackDuringRtlLookup)
{
    constexpr DWORD           lookupRangeSize = 16;
    alignas(16) unsigned char lookupRange[lookupRangeSize]{};
    const auto                base  = reinterpret_cast<DWORD64>(lookupRange);
    const auto                table = base | 3;
    CloseHandleFence          callbackFence;
    ASSERT_TRUE(::RtlInstallFunctionTableCallback(
        table, base, lookupRangeSize,
        [](DWORD64, void* context) -> PRUNTIME_FUNCTION
        {
            static_cast<CloseHandleFence*>(context)->PassThrough();
            return nullptr;
        },
        &callbackFence, nullptr));
    const std::unique_ptr<RUNTIME_FUNCTION, decltype(&::RtlDeleteFunctionTable)>
        registration(reinterpret_cast<PRUNTIME_FUNCTION>(table), ::RtlDeleteFunctionTable);

    BlockingProfilerApi profilerApi;
    auto                guard = std::make_unique<StackWalkGuard>(&profilerApi, 1s);
    ASSERT_TRUE(guard->WaitForInitialization());
    ASSERT_TRUE(callbackFence.ParkOwner());
    CONTEXT context{};
    context.Rip = base;
    continuous_profiler::CapturedFrame frame{};
    ASSERT_TRUE(guard->PostRtlFrame0Probe(context, frame));
    if (!callbackFence.WaitForCloseAttempt())
    {
        callbackFence.ReleaseOwner();
        FAIL() << "The RTL lookup did not enter the registered callback.";
    }

    auto* retainedGuard = guard.get();
    guard->RequestShutdown();
    auto shutdown = std::async(std::launch::async, [&] { return StackWalkGuard::WaitForShutdown(guard, 0); });
    EXPECT_EQ(std::future_status::timeout, shutdown.wait_for(50ms));
    callbackFence.ReleaseOwner();
    ASSERT_EQ(std::future_status::ready, shutdown.wait_for(1s));
    EXPECT_TRUE(shutdown.get());
    if (guard == nullptr)
    {
        guard.reset(retainedGuard);
        guard->WaitForShutdown();
    }
}

TEST(StackWalkGuardTest, SnapshotsRtlProbeContextBeforeScheduling)
{
    BlockingProfilerApi                  profilerApi;
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(1));
    ProfilerStackCapture::StackWalkGuardTestPeer::ParkWorker(guard);

    CONTEXT context{};
    context.Rip = 0x12345678;
    continuous_profiler::CapturedFrame frame{};

    ASSERT_TRUE(guard.PostRtlFrame0Probe(context, frame));

    // The worker is parked, so changing caller-owned storage cannot race the
    // assertion. The request must already contain its own input snapshot.
    context.Rip = 0;
    EXPECT_EQ(0x12345678, ProfilerStackCapture::StackWalkGuardTestPeer::StagedFrame0Rip(guard));
}
#endif

TEST(StackWalkGuardTest, InitializesProfilerThreadBeforeAcceptingAProbe)
{
    BlockingProfilerApi                  profilerApi;
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(1));

    ASSERT_TRUE(guard.WaitForInitialization());
    ASSERT_TRUE(guard.PostDssProbe());
    EXPECT_EQ(ProfilerStackCapture::StackWalkGuard::ProbeResult::Success, guard.AwaitProbeResult());
    EXPECT_EQ(1, profilerApi.InitializeCalls());
}
#endif
