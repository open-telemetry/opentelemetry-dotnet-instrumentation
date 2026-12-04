#include "pch.h"

#include "../../src/OpenTelemetry.AutoInstrumentation.Native/continuous_profiler.h"
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/runtime_capture.h"
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/stack_capturer.h"
#if defined(_WIN32)
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/clr_runtime_capture.h"
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/netfx_runtime_capture.h"
#include "../../src/OpenTelemetry.AutoInstrumentation.Native/stack_walk_guard.h"
#endif

#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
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
        guard.worker_ = std::make_unique<std::thread>([&guard]() { guard.WorkerLoop(); });
        std::unique_lock<std::mutex> lock(guard.mutex_);
        if (!guard.cv_.wait_for(lock, std::chrono::seconds(1),
                                [&guard]() { return guard.state_ == StackWalkGuard::State::Idle; }))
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

    void WaitForShutdown() noexcept override {}

    int  deliveredFrames = 0;
    bool stopped         = false;

private:
    ContinuousProfiler* profiler_;
    MidCaptureAction    action_;
};

class CallbackRuntimeCapture final : public ProfilerStackCapture::IRuntimeCapture
{
public:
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

    void WaitForShutdown() noexcept override
    {
        waitedForShutdown = true;
    }

    std::function<void()> onCapture;
    bool                  ready             = true;
    int                   captureCalls      = 0;
    bool                  resumed           = false;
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

    void WaitForShutdown() noexcept override
    {
        std::unique_lock<std::mutex> lock(mutex_);
        waiting_ = true;
        cv_.notify_all();
        cv_.wait(lock, [this] { return released_; });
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
            parked_   = false;
            released_ = false;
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
        std::lock_guard<std::mutex> lock(fenceMutex_);
    }

private:
    std::mutex              fenceMutex_;
    std::mutex              stateMutex_;
    std::condition_variable stateCv_;
    std::thread             owner_;
    bool                    parked_   = false;
    bool                    released_ = false;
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
        return {Open, Close, Suspend, Resume, GetContext};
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
        Record(HandleEvent::ResumeRuntime, runtimeSuspended_, false);
        if (fenceOnRuntimeSuspend != nullptr)
        {
            fenceOnRuntimeSuspend->ReleaseOwner();
        }
        return S_OK;
    }

    static constexpr DWORD   CanaryId = 100;
    std::vector<HandleEvent> events;
    int                      closeCalls                = 0;
    int                      closeWhileThreadSuspended = 0;
    CloseHandleFence*        fenceOnRuntimeSuspend     = nullptr;
    CloseHandleFence*        fenceOnTargetSuspend      = nullptr;
    CloseHandleFence*        fenceOnCanarySuspend      = nullptr;
    bool                     fenceParked               = false;
    bool                     throwOnCapture            = false;
    HRESULT                  captureResult             = S_OK;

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
            return reinterpret_cast<HANDLE>(ProbeId);
        }
        api.events.push_back(id == CanaryId ? HandleEvent::OpenCanary : HandleEvent::OpenTarget);
        return reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(id));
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
                fence = api.targetSuspended_ && api.fenceOnTargetSuspend != nullptr     ? api.fenceOnTargetSuspend
                        : api.canarySuspended_ && api.fenceOnCanarySuspend != nullptr   ? api.fenceOnCanarySuspend
                        : api.runtimeSuspended_ && api.fenceOnRuntimeSuspend != nullptr ? api.fenceOnRuntimeSuspend
                                                                                        : nullptr;
            }
            if (fence != nullptr)
            {
                fence->PassThrough();
            }
            api.RecordEvent(HandleEvent::CloseProbe);
            return TRUE;
        }
        if (api.fenceOnTargetSuspend != nullptr)
        {
            api.fenceOnTargetSuspend->PassThrough();
        }
        if (api.fenceOnCanarySuspend != nullptr)
        {
            api.fenceOnCanarySuspend->PassThrough();
        }
        std::lock_guard<std::mutex> lock(api.mutex_);
        ++api.closeCalls;
        if (api.targetSuspended_ || api.canarySuspended_)
        {
            ++api.closeWhileThreadSuspended;
        }
        api.events.push_back(id == CanaryId ? HandleEvent::CloseCanary : HandleEvent::CloseTarget);
        return TRUE;
    }

    static DWORD WINAPI Suspend(HANDLE handle)
    {
        auto&      api    = *instance_;
        const bool canary = reinterpret_cast<ULONG_PTR>(handle) == CanaryId;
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
        return 0;
    }

    static DWORD WINAPI Resume(HANDLE handle)
    {
        auto&      api    = *instance_;
        const bool canary = reinterpret_cast<ULONG_PTR>(handle) == CanaryId;
        api.Record(canary ? HandleEvent::ResumeCanary : HandleEvent::ResumeTarget,
                   canary ? api.canarySuspended_ : api.targetSuspended_, false);
        if (!canary && api.fenceOnTargetSuspend != nullptr)
        {
            api.fenceOnTargetSuspend->ReleaseOwner();
        }
        if (canary && api.fenceOnCanarySuspend != nullptr)
        {
            api.fenceOnCanarySuspend->ReleaseOwner();
        }
        return 1;
    }

    static BOOL WINAPI GetContext(HANDLE, LPCONTEXT context)
    {
#if defined(_M_AMD64)
        context->Rip = 0x12345678;
#else
        (void)context;
#endif
        return TRUE;
    }

    static constexpr ULONG_PTR        ProbeId   = static_cast<ULONG_PTR>(-2);
    inline static CloseHandleTestApi* instance_ = nullptr;
    std::mutex                        mutex_;
    bool                              runtimeSuspended_ = false;
    bool                              targetSuspended_  = false;
    bool                              canarySuspended_  = false;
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
    const std::vector<Event> expected{Event::OpenTarget,    Event::OpenCanary,        Event::SuspendTarget,
                                      Event::OpenProbe,     Event::CloseProbeStarted, Event::CloseProbe,
                                      Event::SuspendCanary, Event::OpenProbe,         Event::CloseProbeStarted,
                                      Event::CloseProbe,    Event::Capture,           Event::ResumeCanary,
                                      Event::ResumeTarget,  Event::CloseCanary,       Event::CloseTarget};
    EXPECT_EQ(expected, api.events);
    EXPECT_EQ(2, api.closeCalls);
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
    const std::vector<Event> expected{Event::OpenTarget,    Event::OpenCanary,        Event::SuspendTarget,
                                      Event::OpenProbe,     Event::CloseProbeStarted, Event::CloseProbe,
                                      Event::SuspendCanary, Event::OpenProbe,         Event::CloseProbeStarted,
                                      Event::CloseProbe,    Event::Capture,           Event::ResumeCanary,
                                      Event::ResumeTarget,  Event::CloseCanary,       Event::CloseTarget};
    EXPECT_EQ(expected, api.events);
    EXPECT_EQ(2, api.closeCalls);
    EXPECT_EQ(0, api.closeWhileThreadSuspended);
}

TEST(StackCaptureHandleOrderTest, NetFxCloseHandleProbeTimeoutCancelsTheRemainingTargets)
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

        EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
        capturer->RequestShutdown();
        capturer->WaitForShutdown();

        EXPECT_TRUE(context.cancellationRequested);
        ASSERT_TRUE(observed->fenceParked);
        EXPECT_EQ(observed->events.size(), FindEventIndex(observed->events, Event::OpenTarget, 1));
        EXPECT_EQ(observed->events.size(), FindEventIndex(observed->events, Event::Capture));
        EXPECT_EQ(0, observed->closeWhileThreadSuspended);

        const auto targetResumed = FindEventIndex(observed->events, Event::ResumeTarget);
        const auto targetClosed  = FindEventIndex(observed->events, Event::CloseTarget);
        ASSERT_LT(targetResumed, observed->events.size());
        EXPECT_LT(targetResumed, targetClosed);
        if (failCanaryProbe)
        {
            const auto canaryResumed = FindEventIndex(observed->events, Event::ResumeCanary);
            const auto canaryClosed  = FindEventIndex(observed->events, Event::CloseCanary);
            ASSERT_LT(canaryResumed, observed->events.size());
            EXPECT_LT(canaryResumed, canaryClosed);
        }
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

// Pico's CloseHandle fence is native-only: after ResumeThread, its owner can
// release the fence without re-entering the CLR, even while runtime suspension
// remains active.
TEST(StackCaptureHandleOrderTest, ClrTargetProbeTimeoutResumesAndClosesTargetAfterProbeFailure)
{
    using Event = HandleEvent;
    CloseHandleFence fence;
    auto             api           = std::make_unique<CloseHandleTestApi>();
    auto*            observed      = api.get();
    observed->fenceOnTargetSuspend = &fence;
    auto runtime  = std::make_unique<ProfilerStackCapture::ClrRuntimeCapture>(observed, std::chrono::milliseconds(50),
                                                                              observed->Operations());
    auto capturer = ProfilerStackCapture::CreateStackCapturer(std::move(api), std::move(runtime));
    ASSERT_TRUE(capturer->IsReady());
    ProfilerStackCapture::StackSnapshotCallbackContext context{};

    EXPECT_EQ(S_FALSE, capturer->CaptureStacks({1, 2}, &context));
    capturer->RequestShutdown();
    capturer->WaitForShutdown();

    ASSERT_TRUE(observed->fenceParked);
    const auto probeStarted   = FindEventIndex(observed->events, Event::CloseProbeStarted, 1);
    const auto resumed        = FindEventIndex(observed->events, Event::ResumeTarget);
    const auto probeClosed    = FindEventIndex(observed->events, Event::CloseProbe, 1);
    const auto targetClosed   = FindEventIndex(observed->events, Event::CloseTarget);
    const auto runtimeResumed = FindEventIndex(observed->events, Event::ResumeRuntime);
    EXPECT_LT(FindEventIndex(observed->events, Event::CloseProbeStarted),
              FindEventIndex(observed->events, Event::CloseProbe));
    EXPECT_LT(probeStarted, resumed);
    EXPECT_LT(resumed, probeClosed);
    EXPECT_LT(resumed, targetClosed);
    EXPECT_LT(targetClosed, runtimeResumed);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    EXPECT_EQ(observed->events.size(), FindEventIndex(observed->events, Event::SeedlessDss, 1));
    EXPECT_EQ(observed->events.size(), FindEventIndex(observed->events, Event::Capture));
}

TEST(StackCaptureHandleOrderTest, ClrClosesEachFallbackHandleAfterItsTargetResumes)
{
    using Event = HandleEvent;
    const std::vector<Event> expected{Event::SuspendRuntime, Event::OpenProbe,    Event::CloseProbeStarted,
                                      Event::CloseProbe,     Event::SeedlessDss,  Event::OpenTarget,
                                      Event::SuspendTarget,  Event::OpenProbe,    Event::CloseProbeStarted,
                                      Event::CloseProbe,     Event::Capture,      Event::ResumeTarget,
                                      Event::CloseTarget,    Event::SeedlessDss,  Event::OpenTarget,
                                      Event::SuspendTarget,  Event::OpenProbe,    Event::CloseProbeStarted,
                                      Event::CloseProbe,     Event::Capture,      Event::ResumeTarget,
                                      Event::CloseTarget,    Event::ResumeRuntime};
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
        EXPECT_EQ(0, observed->closeWhileThreadSuspended);
    }
}

TEST(StackCaptureHandleOrderTest, ClrFallbackExceptionResumesTargetBeforeClosingHandle)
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

    EXPECT_EQ(E_FAIL, capturer->CaptureStacks({1, 2}, &context));

    const std::vector<Event> expected{Event::SuspendRuntime, Event::OpenProbe,    Event::CloseProbeStarted,
                                      Event::CloseProbe,     Event::SeedlessDss,  Event::OpenTarget,
                                      Event::SuspendTarget,  Event::OpenProbe,    Event::CloseProbeStarted,
                                      Event::CloseProbe,     Event::Capture,      Event::ResumeTarget,
                                      Event::CloseTarget,    Event::ResumeRuntime};
    EXPECT_EQ(expected, observed->events);
    EXPECT_EQ(1, observed->closeCalls);
    EXPECT_EQ(0, observed->closeWhileThreadSuspended);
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

TEST(StackWalkGuardTest, WaitForShutdownJoinsAnInFlightProbe)
{
    BlockingProfilerApi                  profilerApi;
    ProfilerStackCapture::StackWalkGuard guard(&profilerApi, std::chrono::seconds(1), std::chrono::seconds(5));

    ASSERT_TRUE(guard.ScheduleDssProbe(1));
    profilerApi.WaitUntilProbeStarts();

    auto shutdown = std::async(std::launch::async,
                               [&guard]
                               {
                                   guard.RequestShutdown();
                                   guard.WaitForShutdown();
                               });
    EXPECT_EQ(std::future_status::timeout, shutdown.wait_for(std::chrono::milliseconds(20)));

    profilerApi.Release();
    ASSERT_EQ(std::future_status::ready, shutdown.wait_for(std::chrono::seconds(1)));
    shutdown.get();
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
