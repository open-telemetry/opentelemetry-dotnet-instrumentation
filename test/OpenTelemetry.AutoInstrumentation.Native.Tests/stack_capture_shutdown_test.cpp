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
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

using namespace continuous_profiler;

#if defined(_WIN32)
namespace ProfilerStackCapture
{

class StackWalkGuardTestPeer
{
public:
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
        return S_OK;
    }

    void ResumeRuntime() noexcept override
    {
        resumed = true;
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

    std::function<void()> onCapture;
    bool                  ready             = true;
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
    CloseTarget,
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

    bool WaitForCloseAttempt()
    {
        std::unique_lock<std::mutex> lock(stateMutex_);
        return stateCv_.wait_for(lock, std::chrono::seconds(1), [this] { return closeAttempted_; });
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
        return {Open, LastError, Close, Suspend, Resume, GetContext, Wait};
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
            return E_FAIL; // Force the .NET native fallback.
        }
        RecordEvent(HandleEvent::Capture);
        if (throwOnCapture)
        {
            throw std::runtime_error("Test capture exception");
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

    static constexpr DWORD   CanaryId = 100;
    std::vector<HandleEvent> events;
    int                      closeCalls                 = 0;
    int                      closeWhileThreadSuspended  = 0;
    int                      closesOnCaller             = 0;
    CloseHandleFence*        fenceOnRuntimeSuspend      = nullptr;
    CloseHandleFence*        fenceOnTargetSuspend       = nullptr;
    CloseHandleFence*        fenceOnCanarySuspend       = nullptr;
    CloseHandleFence*        fenceOnAnyProbe            = nullptr;
    CloseHandleFence*        fenceOnActualClose         = nullptr;
    CloseHandleFence*        fenceOnCanaryClose         = nullptr;
    DWORD                    fencedTargetId             = 0;
    BOOL                     actualCloseResult          = TRUE;
    BOOL                     probeCloseResult           = TRUE;
    DWORD                    exitedBeforeSuspendId      = 0;
    DWORD                    exitOnSuspendId            = 0;
    DWORD                    exitOnContextId            = 0;
    size_t                   failCloseProbeNumber       = 0;
    DWORD                    openFailureId              = 0;
    DWORD                    openFailureError           = ERROR_ACCESS_DENIED;
    DWORD                    contextFailureId           = 0;
    bool                     failProbeOpen              = false;
    bool                     fenceParked                = false;
    bool                     throwOnCapture             = false;
    HRESULT                  captureResult              = S_OK;
    HRESULT                  resumeRuntimeResult        = S_OK;
    DWORD                    targetResumeResult         = 1;
    DWORD                    canaryResumeResult         = 1;
    DWORD                    targetSuspendPreviousCount = 0;
    DWORD                    canarySuspendPreviousCount = 0;

private:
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
        (void)access;
        if (id == ::GetCurrentThreadId())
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
        if (!canary && api.fenceOnTargetSuspend != nullptr && (api.fencedTargetId == 0 || api.fencedTargetId == id))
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
        const DWORD previousSuspendCount    = canary ? api.canarySuspendPreviousCount : api.targetSuspendPreviousCount;
        const bool  resumedCaptureIncrement = result != static_cast<DWORD>(-1) && result == previousSuspendCount + 1;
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
        auto&      api = *instance_;
        const auto id  = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(handle));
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
    ProfilerStackCapture::StackSnapshotCallbackContext context{
        [](ProfilerStackCapture::StackSnapshotCallbackContext*) -> HRESULT
        { throw std::runtime_error("Test frame callback exception"); }};

    EXPECT_EQ(S_FALSE, ProfilerStackCapture::StackSnapshotCallbackDefault(0, 0, 0, 0, nullptr, &context));
    EXPECT_TRUE(context.cancellationRequested);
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
TEST(StackCaptureHandleOrderTest, NetFxResumesBothThreadsBeforeClosingHandles)
{
    using Event = HandleEvent;
    CloseHandleTestApi api;
    {
        ProfilerStackCapture::NetFxCaptureOptions options;
        options.threadOperations = api.Operations();
        ProfilerStackCapture::NetFxRuntimeCapture runtime(&api, options);
        wchar_t                                   name[] = WStr("OpenTelemetry Profiler Canary Thread");
        runtime.OnThreadNameChanged(api.CanaryId, ARRAYSIZE(name) - 1, name);
        runtime.OnThreadAssignedToOSThread(api.CanaryId, api.CanaryId);
        ASSERT_TRUE(runtime.IsReady());
        ProfilerStackCapture::StackSnapshotCallbackContext context{};

        EXPECT_EQ(S_OK, runtime.CaptureStack(1, &context));
    }
    const std::vector<Event> expected{Event::OpenTarget,       Event::OpenCanary,        Event::SuspendTarget,
                                      Event::GetContextTarget, Event::OpenProbe,         Event::CloseProbeStarted,
                                      Event::CloseProbe,       Event::SuspendCanary,     Event::GetContextCanary,
                                      Event::OpenProbe,        Event::CloseProbeStarted, Event::CloseProbe,
                                      Event::Capture,          Event::ResumeCanary,      Event::ResumeTarget,
                                      Event::CloseCanary,      Event::CloseTarget};
    EXPECT_EQ(expected, api.events);
    EXPECT_EQ(2, api.closeCalls);
    EXPECT_EQ(2, api.closesOnCaller);
    EXPECT_EQ(0, api.closeWhileThreadSuspended);
}

TEST(StackCaptureHandleOrderTest, NetFxClosesHandlesAfterResumeWhenCaptureFails)
{
    using Event = HandleEvent;
    CloseHandleTestApi api;
    api.captureResult = E_FAIL;
    {
        ProfilerStackCapture::NetFxCaptureOptions options;
        options.threadOperations = api.Operations();
        ProfilerStackCapture::NetFxRuntimeCapture runtime(&api, options);
        wchar_t                                   name[] = WStr("OpenTelemetry Profiler Canary Thread");
        runtime.OnThreadNameChanged(api.CanaryId, ARRAYSIZE(name) - 1, name);
        runtime.OnThreadAssignedToOSThread(api.CanaryId, api.CanaryId);
        ASSERT_TRUE(runtime.IsReady());
        ProfilerStackCapture::StackSnapshotCallbackContext context{};

        EXPECT_EQ(E_FAIL, runtime.CaptureStack(1, &context));
    }
    const std::vector<Event> expected{Event::OpenTarget,       Event::OpenCanary,        Event::SuspendTarget,
                                      Event::GetContextTarget, Event::OpenProbe,         Event::CloseProbeStarted,
                                      Event::CloseProbe,       Event::SuspendCanary,     Event::GetContextCanary,
                                      Event::OpenProbe,        Event::CloseProbeStarted, Event::CloseProbe,
                                      Event::Capture,          Event::ResumeCanary,      Event::ResumeTarget,
                                      Event::CloseCanary,      Event::CloseTarget};
    EXPECT_EQ(expected, api.events);
    EXPECT_EQ(2, api.closeCalls);
    EXPECT_EQ(0, api.closeWhileThreadSuspended);
}

TEST(StackCaptureHandleOrderTest, NetFxCaptureExceptionDiscardsCohortAndClosesHandles)
{
    using Event              = HandleEvent;
    auto  api                = std::make_unique<CloseHandleTestApi>();
    auto* observed           = api.get();
    observed->throwOnCapture = true;

    ProfilerStackCapture::NetFxCaptureOptions options;
    options.threadOperations = observed->Operations();
    auto    runtime          = std::make_unique<ProfilerStackCapture::NetFxRuntimeCapture>(observed, options);
    wchar_t name[]           = WStr("OpenTelemetry Profiler Canary Thread");
    runtime->OnThreadNameChanged(observed->CanaryId, ARRAYSIZE(name) - 1, name);
    runtime->OnThreadAssignedToOSThread(observed->CanaryId, observed->CanaryId);
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_TRUE(context.cancellationRequested);
    EXPECT_TRUE(capturer->IsReady());
    EXPECT_EQ(1, std::count(observed->events.begin(), observed->events.end(), Event::Capture));
    EXPECT_EQ(2, observed->closeCalls);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
}

TEST(StackCaptureHandleOrderTest, NetFxProbeTimeoutSkipsTargetsAfterWorkerClosesHandles)
{
    using Event = HandleEvent;
    for (const bool failCanaryProbe : {false, true})
    {
        SCOPED_TRACE(failCanaryProbe);
        CloseHandleFence fence;
        auto             api      = std::make_unique<CloseHandleTestApi>();
        auto*            observed = api.get();
        if (failCanaryProbe)
        {
            observed->fenceOnCanarySuspend = &fence;
        }
        else
        {
            observed->fenceOnTargetSuspend = &fence;
        }

        ProfilerStackCapture::NetFxCaptureOptions options;
        options.probeTimeout     = std::chrono::milliseconds(50);
        options.threadOperations = observed->Operations();
        auto    runtime          = std::make_unique<ProfilerStackCapture::NetFxRuntimeCapture>(observed, options);
        wchar_t name[]           = WStr("OpenTelemetry Profiler Canary Thread");
        runtime->OnThreadNameChanged(observed->CanaryId, ARRAYSIZE(name) - 1, name);
        runtime->OnThreadAssignedToOSThread(observed->CanaryId, observed->CanaryId);
        auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
        ASSERT_TRUE(capturer->IsReady());
        ProfilerStackCapture::StackSnapshotCallbackContext context{};

        EXPECT_EQ(S_OK, capturer->CaptureStacks({1, 2}, &context));
        capturer->RequestShutdown();
        capturer->WaitForShutdown();

        EXPECT_FALSE(context.cancellationRequested);
        EXPECT_TRUE(observed->fenceParked);
        EXPECT_EQ(4, observed->closeCalls);
        EXPECT_EQ(0, observed->closesOnCaller);
        EXPECT_EQ(0, observed->closeWhileThreadSuspended);
        EXPECT_EQ(observed->events.size(), FindEventIndex(observed->events, Event::Capture));
        EXPECT_LT(FindEventIndex(observed->events, Event::CloseTarget),
                  FindEventIndex(observed->events, Event::OpenTarget, 1));
    }
}

TEST(StackCaptureHandleOrderTest, NetFxTimedOutClosePairParksAdmissionUntilBothCloseOrShutdown)
{
    using namespace std::chrono_literals;
    for (const bool shutdownDuringFirstClose : {false, true})
    {
        SCOPED_TRACE(shutdownDuringFirstClose);
        CloseHandleFence probeFence;
        CloseHandleFence canaryCloseFence;
        CloseHandleFence targetCloseFence;
        ASSERT_TRUE(canaryCloseFence.ParkOwner());
        ASSERT_TRUE(targetCloseFence.ParkOwner());

        auto  api                      = std::make_unique<CloseHandleTestApi>();
        auto* observed                 = api.get();
        observed->fenceOnCanarySuspend = &probeFence;
        observed->fenceOnCanaryClose   = &canaryCloseFence;
        observed->fenceOnActualClose   = &targetCloseFence;
        ProfilerStackCapture::NetFxCaptureOptions options;
        options.probeTimeout     = 50ms;
        options.threadOperations = observed->Operations();
        auto    runtime          = std::make_unique<ProfilerStackCapture::NetFxRuntimeCapture>(observed, options);
        wchar_t name[]           = WStr("OpenTelemetry Profiler Canary Thread");
        runtime->OnThreadNameChanged(observed->CanaryId, ARRAYSIZE(name) - 1, name);
        runtime->OnThreadAssignedToOSThread(observed->CanaryId, observed->CanaryId);
        auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
        ASSERT_TRUE(capturer->IsReady());

        ProfilerStackCapture::StackSnapshotCallbackContext context{};
        auto       capture = std::async(std::launch::async, [&] { return capturer->CaptureStacks({1, 2}, &context); });
        const auto captureStatus = capture.wait_for(1s);
        if (captureStatus != std::future_status::ready)
        {
            canaryCloseFence.ReleaseOwner();
            targetCloseFence.ReleaseOwner();
        }
        EXPECT_EQ(S_FALSE, capture.get());
        ASSERT_EQ(std::future_status::ready, captureStatus);
        EXPECT_TRUE(context.cancellationRequested);
        EXPECT_TRUE(canaryCloseFence.WaitForCloseAttempt());

        auto admission = std::async(std::launch::async, [&] { return capturer->WaitForCaptureReady(); });
        EXPECT_EQ(std::future_status::timeout, admission.wait_for(20ms));
        if (shutdownDuringFirstClose)
        {
            capturer->RequestShutdown();
        }
        else
        {
            canaryCloseFence.ReleaseOwner();
            EXPECT_TRUE(targetCloseFence.WaitForCloseAttempt());
            EXPECT_EQ(std::future_status::timeout, admission.wait_for(20ms));
            targetCloseFence.ReleaseOwner();
        }
        const auto admissionStatus = admission.wait_for(1s);
        capturer->RequestShutdown();
        canaryCloseFence.ReleaseOwner();
        targetCloseFence.ReleaseOwner();
        EXPECT_EQ(std::future_status::ready, admissionStatus);
        EXPECT_EQ(!shutdownDuringFirstClose, admission.get());
        EXPECT_TRUE(capturer->WaitForShutdown());

        EXPECT_EQ(1, std::count(observed->events.begin(), observed->events.end(), HandleEvent::OpenTarget));
        EXPECT_EQ(1, std::count(observed->events.begin(), observed->events.end(), HandleEvent::CloseCanary));
        EXPECT_EQ(shutdownDuringFirstClose ? 0 : 1,
                  std::count(observed->events.begin(), observed->events.end(), HandleEvent::CloseTarget));
        EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    }
}

TEST(ThreadSuspensionGuardTest, ConfirmedExitDuringContextAcquisitionDischargesSuspension)
{
    CloseHandleTestApi api;
    api.exitOnContextId                                  = 1;
    const auto                                operations = api.Operations();
    ProfilerStackCapture::ThreadCaptureHandle handle(1, operations);
    ASSERT_EQ(S_OK, handle.Status());
    using ProfilerStackCapture::ThreadCaptureState;
    ThreadCaptureState state(ThreadCaptureState::ContextFailureCleanup::Worker);
    {
        ProfilerStackCapture::ThreadSuspensionGuard suspension(handle, state);
        EXPECT_FALSE(static_cast<bool>(suspension));
        EXPECT_EQ(S_FALSE, suspension.Status());
    }
    EXPECT_EQ(ProfilerStackCapture::CloseDisposition::Direct, state.Disposition());
    EXPECT_EQ(0, std::count(api.events.begin(), api.events.end(), HandleEvent::ResumeTarget));
    EXPECT_TRUE(static_cast<bool>(handle));
    EXPECT_TRUE(handle.Close());
    EXPECT_FALSE(static_cast<bool>(handle));
    EXPECT_EQ(E_FAIL, handle.Status());
}

TEST(StackCaptureHandleOrderTest, ExitedTargetIsSkippedAndTheRestOfTheCohortIsCaptured)
{
    using Event = HandleEvent;
    for (const bool exitBeforeSuspend : {false, true})
    {
        SCOPED_TRACE(exitBeforeSuspend);
        auto  api      = std::make_unique<CloseHandleTestApi>();
        auto* observed = api.get();
        if (exitBeforeSuspend)
            observed->exitedBeforeSuspendId = 1;
        else
            observed->exitOnSuspendId = 1;

        ProfilerStackCapture::NetFxCaptureOptions options;
        options.threadOperations = observed->Operations();
        auto    runtime          = std::make_unique<ProfilerStackCapture::NetFxRuntimeCapture>(observed, options);
        wchar_t name[]           = WStr("OpenTelemetry Profiler Canary Thread");
        runtime->OnThreadNameChanged(observed->CanaryId, ARRAYSIZE(name) - 1, name);
        runtime->OnThreadAssignedToOSThread(observed->CanaryId, observed->CanaryId);
        auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
        ASSERT_TRUE(capturer->IsReady());
        ProfilerStackCapture::StackSnapshotCallbackContext context{};

        EXPECT_EQ(S_OK, capturer->CaptureStacks({1, 2}, &context));
        EXPECT_FALSE(context.cancellationRequested);
        EXPECT_EQ(exitBeforeSuspend ? 1 : 2,
                  std::count(observed->events.begin(), observed->events.end(), Event::SuspendTarget));
        EXPECT_EQ(1u, std::count(observed->events.begin(), observed->events.end(), Event::GetContextTarget));
        EXPECT_EQ(1u, std::count(observed->events.begin(), observed->events.end(), Event::Capture));
        EXPECT_EQ(2u, std::count(observed->events.begin(), observed->events.end(), Event::CloseProbe));
        EXPECT_EQ(2u, std::count(observed->events.begin(), observed->events.end(), Event::CloseTarget));
        EXPECT_EQ(2u, std::count(observed->events.begin(), observed->events.end(), Event::CloseCanary));
        EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    }
}

TEST(StackCaptureHandleOrderTest, OpenThreadFailureDistinguishesExitedTargetFromMemberFailure)
{
    using Event = HandleEvent;
    const DWORD errors[]{ERROR_INVALID_PARAMETER, ERROR_ACCESS_DENIED};
    for (const DWORD error : errors)
    {
        SCOPED_TRACE(error);
        const HRESULT expectedResult = error == ERROR_INVALID_PARAMETER ? S_OK : E_FAIL;
        auto          api            = std::make_unique<CloseHandleTestApi>();
        auto*         observed       = api.get();
        observed->openFailureId      = 1;
        observed->openFailureError   = error;

        ProfilerStackCapture::NetFxCaptureOptions options;
        options.threadOperations = observed->Operations();
        auto    runtime          = std::make_unique<ProfilerStackCapture::NetFxRuntimeCapture>(observed, options);
        wchar_t name[]           = WStr("OpenTelemetry Profiler Canary Thread");
        runtime->OnThreadNameChanged(observed->CanaryId, ARRAYSIZE(name) - 1, name);
        runtime->OnThreadAssignedToOSThread(observed->CanaryId, observed->CanaryId);
        auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
        ASSERT_TRUE(capturer->IsReady());
        ProfilerStackCapture::StackSnapshotCallbackContext context{};

        EXPECT_EQ(expectedResult, capturer->CaptureStacks({1, 2}, &context));
        EXPECT_FALSE(context.cancellationRequested);
        EXPECT_LT(FindEventIndex(observed->events, Event::Capture), observed->events.size());
        capturer->RequestShutdown();
        capturer->WaitForShutdown();
    }
}

TEST(StackCaptureHandleOrderTest, NetFxContextFailureResumesAndClosesWithoutProbingTheFailedSuspension)
{
    using Event = HandleEvent;
    for (const bool failCanaryContext : {false, true})
    {
        SCOPED_TRACE(failCanaryContext);
        auto  api                  = std::make_unique<CloseHandleTestApi>();
        auto* observed             = api.get();
        observed->contextFailureId = failCanaryContext ? observed->CanaryId : 1;

        ProfilerStackCapture::NetFxCaptureOptions options;
        options.threadOperations = observed->Operations();
        auto    runtime          = std::make_unique<ProfilerStackCapture::NetFxRuntimeCapture>(observed, options);
        wchar_t name[]           = WStr("OpenTelemetry Profiler Canary Thread");
        runtime->OnThreadNameChanged(observed->CanaryId, ARRAYSIZE(name) - 1, name);
        runtime->OnThreadAssignedToOSThread(observed->CanaryId, observed->CanaryId);
        auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
        ASSERT_TRUE(capturer->IsReady());
        ProfilerStackCapture::StackSnapshotCallbackContext context{};

        EXPECT_EQ(E_FAIL, capturer->CaptureStacks({1, 2}, &context));
        capturer->RequestShutdown();
        capturer->WaitForShutdown();

        EXPECT_FALSE(context.cancellationRequested);
        EXPECT_EQ(failCanaryContext ? 0 : 1,
                  std::count(observed->events.begin(), observed->events.end(), Event::Capture));
        EXPECT_EQ(2, std::count(observed->events.begin(), observed->events.end(), Event::CloseProbeStarted));
        EXPECT_EQ(2, std::count(observed->events.begin(), observed->events.end(), Event::ResumeTarget));
        EXPECT_EQ(failCanaryContext ? 2 : 1,
                  std::count(observed->events.begin(), observed->events.end(), Event::ResumeCanary));
        EXPECT_EQ(4, observed->closesOnCaller);
        EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    }
}

TEST(StackCaptureHandleOrderTest, ExitedTargetWithFailedActualCloseStopsNetFxCapture)
{
    auto  api                   = std::make_unique<CloseHandleTestApi>();
    auto* observed              = api.get();
    observed->exitOnSuspendId   = 1;
    observed->actualCloseResult = FALSE;

    ProfilerStackCapture::NetFxCaptureOptions options;
    options.probeTimeout     = std::chrono::milliseconds(50);
    options.threadOperations = observed->Operations();
    auto    runtime          = std::make_unique<ProfilerStackCapture::NetFxRuntimeCapture>(observed, options);
    wchar_t name[]           = WStr("OpenTelemetry Profiler Canary Thread");
    runtime->OnThreadNameChanged(observed->CanaryId, ARRAYSIZE(name) - 1, name);
    runtime->OnThreadAssignedToOSThread(observed->CanaryId, observed->CanaryId);
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1}, &context));
    EXPECT_TRUE(context.cancellationRequested);
    EXPECT_FALSE(capturer->IsReady());
    EXPECT_EQ(observed->events.size(), FindEventIndex(observed->events, HandleEvent::Capture));
    capturer->RequestShutdown();
    capturer->WaitForShutdown();
}

#if defined(_M_AMD64)
TEST(StackCaptureHandleOrderTest, ClrThreadResumeFailureFaultsTheServiceAndAbandonsFallbackHandle)
{
    using Event                  = HandleEvent;
    auto  api                    = std::make_unique<CloseHandleTestApi>();
    auto* observed               = api.get();
    observed->targetResumeResult = static_cast<DWORD>(-1);
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(250),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_TRUE(context.cancellationRequested);
    EXPECT_LT(FindEventIndex(observed->events, Event::ResumeTarget),
              FindEventIndex(observed->events, Event::ResumeRuntime));
    EXPECT_EQ(observed->events.size(), FindEventIndex(observed->events, Event::CloseTarget));

    const auto eventCount = observed->events.size();
    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_EQ(eventCount, observed->events.size());

    capturer->RequestShutdown();
    capturer->WaitForShutdown();
}

TEST(StackCaptureHandleOrderTest, ClrResumeCountAccountsForAnExistingSuspension)
{
    using Event                          = HandleEvent;
    auto  api                            = std::make_unique<CloseHandleTestApi>();
    auto* observed                       = api.get();
    observed->targetSuspendPreviousCount = 1;
    observed->targetResumeResult         = 2;
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(250),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_OK, capturer->CaptureStacks({1}, &context));
    EXPECT_FALSE(context.cancellationRequested);
    EXPECT_LT(FindEventIndex(observed->events, Event::ResumeTarget),
              FindEventIndex(observed->events, Event::ResumeRuntime));
    EXPECT_LT(FindEventIndex(observed->events, Event::CloseTarget),
              FindEventIndex(observed->events, Event::ResumeRuntime));
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);

    capturer->RequestShutdown();
    capturer->WaitForShutdown();
}
#endif

TEST(StackCaptureHandleOrderTest, NetFxThreadResumeFailureFaultsTheServiceAndAbandonsHandles)
{
    for (const bool failCanaryContext : {false, true})
    {
        SCOPED_TRACE(failCanaryContext);
        auto  api                    = std::make_unique<CloseHandleTestApi>();
        auto* observed               = api.get();
        observed->targetResumeResult = static_cast<DWORD>(-1);
        if (failCanaryContext)
            observed->contextFailureId = observed->CanaryId;

        ProfilerStackCapture::NetFxCaptureOptions options;
        options.threadOperations = observed->Operations();
        auto    runtime          = std::make_unique<ProfilerStackCapture::NetFxRuntimeCapture>(observed, options);
        wchar_t name[]           = WStr("OpenTelemetry Profiler Canary Thread");
        runtime->OnThreadNameChanged(observed->CanaryId, ARRAYSIZE(name) - 1, name);
        runtime->OnThreadAssignedToOSThread(observed->CanaryId, observed->CanaryId);
        auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
        ASSERT_TRUE(capturer->IsReady());
        ProfilerStackCapture::StackSnapshotCallbackContext context{};

        EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
        EXPECT_TRUE(context.cancellationRequested);
        EXPECT_EQ(0, observed->closeCalls);

        const auto eventCount = observed->events.size();
        EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
        EXPECT_EQ(eventCount, observed->events.size());

        capturer->RequestShutdown();
        capturer->WaitForShutdown();
    }
}

#if defined(_M_AMD64)
TEST(StackCaptureHandleOrderTest, ClrRuntimeProbeTimeoutResumesBeforeProbeCloseCompletes)
{
    using Event = HandleEvent;
    CloseHandleFence fence;
    auto             api            = std::make_unique<CloseHandleTestApi>();
    auto*            observed       = api.get();
    observed->fenceOnRuntimeSuspend = &fence;
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(50),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(E_FAIL, capturer->CaptureStacks({1}, &context));
    capturer->RequestShutdown();
    capturer->WaitForShutdown();

    ASSERT_TRUE(observed->fenceParked);
    const auto probeStarted = FindEventIndex(observed->events, Event::CloseProbeStarted);
    const auto resumed      = FindEventIndex(observed->events, Event::ResumeRuntime);
    const auto probeClosed  = FindEventIndex(observed->events, Event::CloseProbe);
    EXPECT_LT(probeStarted, resumed);
    EXPECT_LT(resumed, probeClosed);
    EXPECT_EQ(observed->events.size(), FindEventIndex(observed->events, Event::OpenTarget));
}

TEST(StackCaptureHandleOrderTest, ClrRuntimeResumeFailureStopsCaptureAfterHandlesClose)
{
    using Event                   = HandleEvent;
    auto  api                     = std::make_unique<CloseHandleTestApi>();
    auto* observed                = api.get();
    observed->resumeRuntimeResult = E_FAIL;
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(250),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_TRUE(context.cancellationRequested);
    EXPECT_EQ(2, observed->closeCalls);
    EXPECT_EQ(2, observed->closesOnCaller);

    const auto eventCount = observed->events.size();
    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_EQ(eventCount, observed->events.size());

    capturer->RequestShutdown();
    capturer->WaitForShutdown();
}

TEST(StackCaptureHandleOrderTest, ClrProbeTimeoutSkipsTargetAfterWorkerClosesHandle)
{
    using Event = HandleEvent;
    CloseHandleFence fence;
    auto             api           = std::make_unique<CloseHandleTestApi>();
    auto*            observed      = api.get();
    observed->fenceOnTargetSuspend = &fence;
    observed->fencedTargetId       = 1;
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(50),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_OK, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_FALSE(context.cancellationRequested);
    capturer->RequestShutdown();
    capturer->WaitForShutdown();

    EXPECT_TRUE(observed->fenceParked);
    EXPECT_EQ(1, std::count(observed->events.begin(), observed->events.end(), Event::Capture));
    EXPECT_EQ(2, observed->closeCalls);
    EXPECT_EQ(1, observed->closesOnCaller);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    EXPECT_LT(FindEventIndex(observed->events, Event::CloseTarget),
              FindEventIndex(observed->events, Event::OpenTarget, 1));
    EXPECT_LT(FindEventIndex(observed->events, Event::CloseTarget, 1),
              FindEventIndex(observed->events, Event::ResumeRuntime));
}

TEST(StackCaptureHandleOrderTest, ClrContextFailureClosesOnWorkerAfterResume)
{
    using Event                = HandleEvent;
    auto  api                  = std::make_unique<CloseHandleTestApi>();
    auto* observed             = api.get();
    observed->contextFailureId = 1;
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(250),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(E_FAIL, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_FALSE(context.cancellationRequested);
    EXPECT_EQ(1, std::count(observed->events.begin(), observed->events.end(), Event::Capture));
    EXPECT_EQ(2, std::count(observed->events.begin(), observed->events.end(), Event::CloseProbeStarted));
    EXPECT_EQ(2, std::count(observed->events.begin(), observed->events.end(), Event::ResumeTarget));
    EXPECT_EQ(2, observed->closeCalls);
    EXPECT_EQ(1, observed->closesOnCaller);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    EXPECT_LT(FindEventIndex(observed->events, Event::CloseTarget),
              FindEventIndex(observed->events, Event::ResumeRuntime));
}

TEST(StackCaptureHandleOrderTest, ClrWorkerCloseTimeoutResumesRuntimeAndBlocksNewTargets)
{
    using Event = HandleEvent;
    CloseHandleFence probeFence;
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    auto  api                      = std::make_unique<CloseHandleTestApi>();
    auto* observed                 = api.get();
    observed->fenceOnActualClose   = &fence;
    observed->fenceOnTargetSuspend = &probeFence;
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(50),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    auto       capture = std::async(std::launch::async,
                                    [&]
                                    {
                                  observed->SetCallerThread();
                                  const auto result = capturer->CaptureStacks({1, 2}, &context);
                                  ProfilerStackCapture::StackSnapshotCallbackContext nextContext{};
                                  return std::pair{result, capturer->CaptureStacks({3}, &nextContext)};
                                    });
    const auto status  = capture.wait_for(std::chrono::seconds(2));
    if (status != std::future_status::ready)
    {
        probeFence.ReleaseOwner();
        fence.ReleaseOwner();
    }
    const auto [firstResult, nextResult] = capture.get();
    EXPECT_EQ(std::future_status::ready, status);
    EXPECT_EQ(S_FALSE, firstResult);
    EXPECT_TRUE(context.cancellationRequested);
    EXPECT_EQ(S_FALSE, nextResult);

    // Release the hook only after the sampler returned and refused more work.
    EXPECT_TRUE(fence.WaitForCloseAttempt());
    fence.ReleaseOwner();
    capturer->RequestShutdown();
    capturer->WaitForShutdown();

    EXPECT_EQ(1, std::count(observed->events.begin(), observed->events.end(), Event::OpenTarget));
    EXPECT_EQ(1, std::count(observed->events.begin(), observed->events.end(), Event::ResumeTarget));
    EXPECT_EQ(1, std::count(observed->events.begin(), observed->events.end(), Event::ResumeRuntime));
    EXPECT_EQ(1, observed->closeCalls);
    EXPECT_EQ(0, observed->closesOnCaller);
    EXPECT_LT(FindEventIndex(observed->events, Event::ResumeRuntime),
              FindEventIndex(observed->events, Event::CloseTarget));
}

TEST(StackCaptureHandleOrderTest, ClrFastPathClosesEachFallbackBeforeOpeningNextTarget)
{
    using Event = HandleEvent;
    const std::vector<Event> expected{Event::SuspendRuntime,    Event::OpenProbe,         Event::CloseProbeStarted,
                                      Event::CloseProbe,        Event::SeedlessDss,       Event::OpenTarget,
                                      Event::SuspendTarget,     Event::GetContextTarget,  Event::OpenProbe,
                                      Event::CloseProbeStarted, Event::CloseProbe,        Event::Capture,
                                      Event::ResumeTarget,      Event::CloseTarget,       Event::SeedlessDss,
                                      Event::OpenTarget,        Event::SuspendTarget,     Event::GetContextTarget,
                                      Event::OpenProbe,         Event::CloseProbeStarted, Event::CloseProbe,
                                      Event::Capture,           Event::ResumeTarget,      Event::CloseTarget,
                                      Event::ResumeRuntime};
    for (const HRESULT captureResult : {S_OK, E_FAIL})
    {
        SCOPED_TRACE(captureResult);
        auto  api               = std::make_unique<CloseHandleTestApi>();
        auto* observed          = api.get();
        observed->captureResult = captureResult;
        auto runtime =
            std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(250),
                                                                      observed->Operations());
        auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
        ASSERT_TRUE(capturer->IsReady());
        ProfilerStackCapture::StackSnapshotCallbackContext context{};

        EXPECT_EQ(captureResult, capturer->CaptureStacks({1, 2}, &context));
        capturer->RequestShutdown();
        capturer->WaitForShutdown();

        EXPECT_EQ(expected, observed->events);
        EXPECT_EQ(2, observed->closeCalls);
        EXPECT_EQ(2, observed->closesOnCaller);
        EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    }
}

TEST(StackCaptureHandleOrderTest, ClrFallbackExceptionDiscardsCohortAndClosesHandleAfterResume)
{
    using Event              = HandleEvent;
    auto  api                = std::make_unique<CloseHandleTestApi>();
    auto* observed           = api.get();
    observed->throwOnCapture = true;
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(250),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    EXPECT_TRUE(context.cancellationRequested);
    EXPECT_TRUE(capturer->IsReady());

    const std::vector<Event> expected{Event::SuspendRuntime,    Event::OpenProbe,        Event::CloseProbeStarted,
                                      Event::CloseProbe,        Event::SeedlessDss,      Event::OpenTarget,
                                      Event::SuspendTarget,     Event::GetContextTarget, Event::OpenProbe,
                                      Event::CloseProbeStarted, Event::CloseProbe,       Event::Capture,
                                      Event::ResumeTarget,      Event::CloseTarget,      Event::ResumeRuntime};
    EXPECT_EQ(expected, observed->events);
    EXPECT_EQ(1, observed->closeCalls);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
}

TEST(StackCaptureHandleOrderTest, ClrClosesExitedTargetUnderRuntimeClearance)
{
    using Event               = HandleEvent;
    auto  api                 = std::make_unique<CloseHandleTestApi>();
    auto* observed            = api.get();
    observed->exitOnSuspendId = 1;
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(50),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_OK, capturer->CaptureStacks({1}, &context));
    EXPECT_FALSE(context.cancellationRequested);
    EXPECT_EQ(1, std::count(observed->events.begin(), observed->events.end(), Event::CloseProbeStarted));
    EXPECT_EQ(0, std::count(observed->events.begin(), observed->events.end(), Event::ResumeTarget));
    EXPECT_EQ(1, observed->closesOnCaller);
    EXPECT_LT(FindEventIndex(observed->events, Event::CloseTarget),
              FindEventIndex(observed->events, Event::ResumeRuntime));
}
#endif

TEST(StackWalkGuardTest, RequestShutdownWakesAwaitBeforeTheProbeWorkerFinishes)
{
    BlockingProfilerApi                  profilerApi;
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(1), std::chrono::seconds(5));

    ASSERT_TRUE(guard.ScheduleDssProbe(1));
    auto verdict = std::async(std::launch::async, [&] { return guard.AwaitProbeResult(); });
    profilerApi.WaitUntilProbeStarts();

    guard.RequestShutdown();
    const auto stopReleasedWaiter = verdict.wait_for(std::chrono::seconds(1));
    profilerApi.Release();

    ASSERT_EQ(std::future_status::ready, stopReleasedWaiter);
    EXPECT_EQ(ProfilerStackCapture::StackWalkGuard::ProbeResult::Stopping, verdict.get());
}

TEST(StackWalkGuardTest, ShutdownStillJoinsAnInFlightClrProbe)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    BlockingProfilerApi profilerApi;
    auto                guard = std::make_unique<Guard>(&profilerApi, std::chrono::seconds(1), std::chrono::seconds(5));

    ASSERT_TRUE(guard->ScheduleDssProbe(1));
    profilerApi.WaitUntilProbeStarts();

    auto shutdown = std::async(std::launch::async,
                               [&guard]
                               {
                                   guard->RequestShutdown();
                                   return Guard::WaitForShutdown(guard, 0);
                               });
    EXPECT_EQ(std::future_status::timeout, shutdown.wait_for(std::chrono::milliseconds(20)));

    profilerApi.Release();
    ASSERT_EQ(std::future_status::ready, shutdown.wait_for(std::chrono::seconds(1)));
    EXPECT_TRUE(shutdown.get());
}

TEST(ThreadCaptureStateTest, PostsAfterResumeWhileUnwinding)
{
    using namespace ProfilerStackCapture;
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    CloseHandleTestApi api;
    api.failProbeOpen         = true;
    api.actualCloseResult     = FALSE;
    api.fenceOnActualClose    = &fence;
    const auto     operations = api.Operations();
    StackWalkGuard worker(&api, std::chrono::seconds(1), std::chrono::seconds(5), operations);
    ASSERT_TRUE(worker.WaitForInitialization());
    ThreadCaptureHandle handle(1, operations);
    ASSERT_EQ(S_OK, handle.Status());

    ThreadCaptureState state;
    auto               capture =
        std::async(std::launch::async,
                   [&]
                   {
                       try
                       {
                           ThreadSuspensionGuard target(handle, state);
                           EXPECT_TRUE(static_cast<bool>(target));
                           EXPECT_FALSE(worker.ProbeCloseHandle(state));
                           throw std::runtime_error("Capture failed after the CloseHandle probe");
                       }
                       catch (const std::runtime_error&)
                       {
                           return SettleThreadHandles(state, worker, handle) == ThreadHandleCleanupResult::Posted;
                       }
                   });
    const auto captureStatus = capture.wait_for(std::chrono::seconds(1));
    if (captureStatus != std::future_status::ready)
        fence.ReleaseOwner();
    if (!capture.get())
    {
        fence.ReleaseOwner();
        FAIL() << "The worker declined the close request.";
    }

    EXPECT_EQ(std::future_status::ready, captureStatus);
    EXPECT_EQ(CloseDisposition::Worker, state.Disposition());
    EXPECT_FALSE(static_cast<bool>(handle));
    EXPECT_EQ(E_FAIL, handle.Status());
    EXPECT_TRUE(fence.WaitForCloseAttempt());
    fence.ReleaseOwner();
    EXPECT_EQ(StackWalkGuard::CloseResult::Failed, worker.WaitForClose());
    EXPECT_EQ(0, api.closeWhileThreadSuspended);
    EXPECT_TRUE(worker.HasCloseFailed());
    EXPECT_FALSE(worker.WaitForCaptureReady());
}

TEST(StackWalkGuardTest, ShutdownRetainsBlockedCloseHandleProbeAfterTimeout)
{
    using Guard = ProfilerStackCapture::StackWalkGuard;
    CloseHandleFence fence;
    ASSERT_TRUE(fence.ParkOwner());
    CloseHandleTestApi api;
    api.fenceOnAnyProbe = &fence;
    auto guard = std::make_unique<Guard>(&api, std::chrono::seconds(1), std::chrono::seconds(1), api.Operations());
    ASSERT_TRUE(guard->WaitForInitialization());
    ASSERT_TRUE(guard->ScheduleCloseHandleProbe());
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
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(1), std::chrono::milliseconds(0));
    ProfilerStackCapture::StackWalkGuardTestPeer::ParkWorker(guard);

    ASSERT_TRUE(guard.ScheduleDssProbe());
    EXPECT_EQ(ProfilerStackCapture::StackWalkGuard::ProbeResult::Failed, guard.AwaitProbeResult());
    EXPECT_EQ(ProfilerStackCapture::StackWalkGuard::ProbeResult::Failed,
              ProfilerStackCapture::StackWalkGuardTestPeer::RunWorkerUntilIdle(guard));
}

TEST(StackWalkGuardTest, TimedOutUnclaimedCloseProbeLeavesActualClosePending)
{
    using namespace ProfilerStackCapture;
    CloseHandleTestApi api;
    const auto         operations = api.Operations();
    StackWalkGuard     worker(&api, std::chrono::seconds(1), std::chrono::milliseconds(0), operations);
    ASSERT_TRUE(worker.WaitForInitialization());
    StackWalkGuardTestPeer::ParkWorker(worker);

    ASSERT_TRUE(worker.ScheduleCloseHandleProbe());
    EXPECT_EQ(StackWalkGuard::ProbeResult::Failed, worker.AwaitProbeResult());
    ThreadCaptureHandle handle(1, operations);
    ASSERT_TRUE(worker.PostClose(handle));
    EXPECT_EQ(StackWalkGuard::ProbeResult::Failed, StackWalkGuardTestPeer::RunWorkerUntilIdle(worker));
    EXPECT_EQ(StackWalkGuard::CloseResult::Closed, worker.WaitForClose());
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
        Guard worker(&api, std::chrono::seconds(1), std::chrono::seconds(1), api.Operations());
        ASSERT_TRUE(worker.WaitForInitialization());

        EXPECT_EQ(failProbeOpen ? Guard::ProbeResult::Failed : Guard::ProbeResult::Stopping, worker.ProbeCloseHandle());
        EXPECT_EQ(!failProbeOpen, worker.HasCloseFailed());
        EXPECT_EQ(failProbeOpen, worker.WaitForCaptureReady());
    }
}

TEST(StackWalkGuardTest, InitializationFailureIsReportedAndRejectsProbes)
{
    BlockingProfilerApi                  profilerApi(E_FAIL);
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(1), std::chrono::seconds(1));

    EXPECT_FALSE(guard.WaitForInitialization());
    EXPECT_FALSE(guard.IsIdle());
    EXPECT_FALSE(guard.ScheduleDssProbe());
}

#if defined(_M_AMD64)
TEST(StackWalkGuardTest, SnapshotsRtlProbeContextBeforeScheduling)
{
    BlockingProfilerApi                  profilerApi;
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(1), std::chrono::seconds(1));
    ProfilerStackCapture::StackWalkGuardTestPeer::ParkWorker(guard);

    CONTEXT context{};
    context.Rip = 0x12345678;
    continuous_profiler::CapturedFrame frame{};

    ASSERT_TRUE(guard.ScheduleRtlFrame0Probe(&context, &frame));

    // The worker is parked, so changing caller-owned storage cannot race the
    // assertion. The request must already contain its own input snapshot.
    context.Rip = 0;
    EXPECT_EQ(0x12345678, ProfilerStackCapture::StackWalkGuardTestPeer::StagedFrame0Rip(guard));
}
#endif

TEST(StackWalkGuardTest, InitializesProfilerThreadBeforeAcceptingAProbe)
{
    BlockingProfilerApi                  profilerApi;
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(1), std::chrono::seconds(1));

    ASSERT_TRUE(guard.ScheduleDssProbe());
    EXPECT_EQ(ProfilerStackCapture::StackWalkGuard::ProbeResult::Success, guard.AwaitProbeResult());
    EXPECT_EQ(1, profilerApi.InitializeCalls());
}
#endif
