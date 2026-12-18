// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

// We want to use std::min, not the windows.h macro
#define NOMINMAX
#include "continuous_profiler.h"
#include "stack_capture_types.h"
#include "shutdown_admission.h"
#include "logger.h"
#include <chrono>
#include <map>
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <unordered_set>
#ifndef _WIN32
#include <pthread.h>
#include <codecvt>
#endif

constexpr auto kMaxStringLength = 512UL;

constexpr auto kMaxCodesPerBuffer = 10 * 1000;

// If you change this, consider ThreadSampler.cs too
constexpr auto kSamplesBufferMaximumSize = 200 * 1024;

constexpr auto kSamplesBufferDefaultSize       = 20 * 1024;
constexpr auto kSelectiveSamplingMaxTraces     = 50;
constexpr auto kSelectiveSamplingMaxAgeMinutes = 15;

// If you change these, change ThreadSampler.cs too
constexpr auto kDefaultSamplePeriod = 10000;
constexpr auto kMinimumSamplePeriod = 1000;

constexpr auto kDefaultMaxAllocsPerMinute    = 200;
constexpr auto kStartupAllocationPacedCycles = 10;

// FIXME make configurable (hidden)?
// These numbers were chosen to keep total overhead under 1 MB of RAM in typical cases (name lengths being the biggest
// variable)
constexpr auto kMaxFunctionNameCacheSize            = 5000;
constexpr auto kVolatileFunctionIdentifierCacheSize = 2000;

// If you squint you can make out that the original bones of this came from sample code provided by the dotnet project:
// https://github.com/dotnet/samples/blob/2cf486af936261b04a438ea44779cdc26c613f98/core/profiling/stacksampling/src/sampler.cpp
// That stack sampling project is worth reading for a simpler (though higher overhead) take on thread sampling.

/*
  Locking/threading design:
  We have the following shared data structures:
  - A buffer for captured thread samples, used by a single writing thread and a single (managed) reading one
  - A buffer for captured allocation samples, used by any application thread at any time
  - a name cache (data structure for building humnan-readable stack traces), used during both thread and
    allocation sampling
  - a cache of thread id->thread name (set by each thread itself, used during either sample type)
  - a cache of thread span context state (set by any application thread at any time, used during either sample type)

  In general we want to keep locks "adjacent" to just one data structure and usage of them local to one
  modifying/reading method to simplify analysis.  However, there are some special cases.
  Here are the locks in use:
  - cpu_buffer_lock guarding access to the thread samples buffer
  - allocation_buffer_lock guarding access to the buffer for allocation samples
  - name_cache_lock, guarding the data structures used for function/class name lookup
  - thread_state_lock_ guarding the thread name map
  - thread_span_context_lock guarding that data structure
  - (special) a profiling_lock so only one type of profiling (thread stacks or allocation sample) runs at a time

  The special cases worth calling out about locking behavior are:
  - Because the stack sampler pauses the CLR, to avoid deadlock it needs to know that no application thread
    is holding a lock it needs (e.g., thread_span_context_lock) while it is paused.  So, it acquires
    all the necessary locks at once before pausing the CLR.
  - Because the thread sampler pauses the whole CLR and then proceeds to walk every
    thread's stack (using the name cache for each stack entry), it obviously needs the
    name_cache_lock but we don't want to pay the overhead of locking/unlocking it in that tight loop.
    So, it is acquired once before the iteration of threads start, and unlike other locks,
    the methods for this are specifically coded assuming you own
  - AllocationTick(s - possibly on multiple threads) and the thread sampler can happen concurrently,
    so the profiling_lock is used with unique_lock and shared_lock to ensure that any allocation samples
    are fully processed before pausing the CLR for thread samples.
*/

struct ThreadSampleBatch
{
    std::unique_ptr<std::vector<unsigned char>> buffer;
    uint32_t                                    samplingInterval;
};

static std::mutex        cpu_buffer_lock = std::mutex();
static ThreadSampleBatch cpu_buffer_a;
static ThreadSampleBatch cpu_buffer_b;

static std::mutex                  allocation_buffer_lock = std::mutex();
static std::vector<unsigned char>* allocation_buffer      = new std::vector<unsigned char>();

static std::mutex                 selective_sampling_buffer_lock = std::mutex();
static std::vector<unsigned char> selective_sampling_buffer;
static bool                       selective_sampling_buffer_saturated = false;

static std::mutex                                thread_span_context_lock;
static continuous_profiler::ThreadSpanContextMap thread_span_context_map;

// Keep timestamps as values to handle stalled spans
static std::mutex                                                        selective_sampling_lock;
static std::unordered_map<continuous_profiler::trace_context, long long> selective_sampling_trace_map;
static std::unordered_set<ThreadID>                                      selective_sampling_thread_buffer;

static std::mutex name_cache_lock = std::mutex();

static std::shared_mutex profiling_lock = std::shared_mutex();

static std::atomic<ICorProfilerInfo7*> profiler_info{nullptr}; // After feature sets settle down, perhaps this should
                                                               // be refactored and have a single static instance of
                                                               // ThreadSampler

#ifdef _WIN32
HANDLE STDAPICALLTYPE GetContinuousProfilerReaderMutex()
{
    // The native module is shared by all AppDomains. An unnamed mutex cannot be pre-created or opened by name
    // in another process, and each AppDomain owns a duplicate so unloading one cannot close another's handle.
    static const std::unique_ptr<void, decltype(&::CloseHandle)> readerMutex(::CreateMutexW(nullptr, FALSE, nullptr),
                                                                             &::CloseHandle);
    if (readerMutex == nullptr)
    {
        trace::Logger::Error("Failed to create the continuous profiler reader mutex.");
        return nullptr;
    }

    HANDLE duplicate = nullptr;
    if (!::DuplicateHandle(::GetCurrentProcess(), readerMutex.get(), ::GetCurrentProcess(), &duplicate, 0, FALSE,
                           DUPLICATE_SAME_ACCESS))
    {
        trace::Logger::Error("Failed to duplicate the continuous profiler reader mutex. Error: ", ::GetLastError());
        return nullptr;
    }

    return duplicate;
}
#endif

// Dirt-simple back pressure system to save overhead if managed code is not reading fast enough
bool ThreadSamplingShouldProduceThreadSample()
{
    std::lock_guard<std::mutex> guard(cpu_buffer_lock);
    return cpu_buffer_a.buffer == nullptr || cpu_buffer_b.buffer == nullptr;
}
void ThreadSamplingRecordProducedThreadSample(std::vector<unsigned char>* buf, const uint32_t samplingInterval)
{
    std::unique_ptr<std::vector<unsigned char>> buffer(buf);

    std::lock_guard<std::mutex> guard(cpu_buffer_lock);
    if (cpu_buffer_a.buffer == nullptr)
    {
        cpu_buffer_a = {std::move(buffer), samplingInterval};
    }
    else if (cpu_buffer_b.buffer == nullptr)
    {
        cpu_buffer_b = {std::move(buffer), samplingInterval};
    }
    else
    {
        trace::Logger::Warn("Unexpected buffer drop in ThreadSampling_RecordProducedThreadSample");
    }
}
// Can return 0 if none are pending
int32_t ThreadSamplingConsumeOneThreadSample(const int32_t len, unsigned char* buf, uint32_t* samplingInterval)
{
    if (samplingInterval != nullptr)
    {
        *samplingInterval = 0;
    }

    if (len <= 0 || buf == nullptr || samplingInterval == nullptr)
    {
        trace::Logger::Warn("Unexpected 0/null buffer to ThreadSampling_ConsumeOneThreadSample");
        return 0;
    }

    ThreadSampleBatch batch;
    {
        std::lock_guard<std::mutex> guard(cpu_buffer_lock);
        if (cpu_buffer_a.buffer != nullptr)
        {
            batch        = std::move(cpu_buffer_a);
            cpu_buffer_a = std::move(cpu_buffer_b);
            cpu_buffer_b = {};
        }
    }
    if (batch.buffer == nullptr)
    {
        return 0;
    }

    if (batch.buffer->size() > static_cast<size_t>(len))
    {
        return 0;
    }

    const auto batchLength = batch.buffer->size();
    memcpy(buf, batch.buffer->data(), batchLength);
    *samplingInterval = batch.samplingInterval;
    return static_cast<int32_t>(batchLength);
}

bool SelectiveSamplingShouldProduceThreadSample()
{
    std::lock_guard<std::mutex> guard(selective_sampling_buffer_lock);
    return !selective_sampling_buffer_saturated;
}

void SelectiveSamplingRecordProducedThreadSample(int32_t appendLen, unsigned char* appendBuf)
{
    if (appendLen <= 0 || appendBuf == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> guard(selective_sampling_buffer_lock);

    if (selective_sampling_buffer_saturated)
    {
        return;
    }

    const auto appendSize  = static_cast<size_t>(appendLen);
    const auto maximumSize = static_cast<size_t>(kSamplesBufferMaximumSize);
    const auto currentSize = selective_sampling_buffer.size();
    if (currentSize > maximumSize || appendSize > maximumSize - currentSize)
    {
        selective_sampling_buffer_saturated = true;
        trace::Logger::Warn(
            "Discarding samples for selected threads. Sample batch does not fit in the remaining buffer capacity. "
            "Further captures will be skipped until the buffer is read.");
        return;
    }

    selective_sampling_buffer.insert(selective_sampling_buffer.end(), appendBuf, appendBuf + appendSize);
    if (selective_sampling_buffer.size() == maximumSize)
    {
        selective_sampling_buffer_saturated = true;
    }
}

bool continuous_profiler::trace_context::IsDefault() const
{
    return trace_id_high_ == 0 && trace_id_low_ == 0;
}

bool continuous_profiler::thread_span_context::IsDefault() const
{
    return trace_context_.IsDefault() && span_id_ == 0;
}

void AllocationSamplingAppendToBuffer(int32_t appendLen, unsigned char* appendBuf)
{
    if (appendLen <= 0 || appendBuf == NULL)
    {
        return;
    }
    std::lock_guard<std::mutex> guard(allocation_buffer_lock);

    if (allocation_buffer->size() + appendLen >= kSamplesBufferMaximumSize)
    {
        trace::Logger::Warn("Discarding captured allocation sample. Allocation buffer is full.");
        return;
    }
    allocation_buffer->insert(allocation_buffer->end(), appendBuf, appendBuf + appendLen);
}

// Can return 0
static int32_t AllocationSamplingConsumeAndReplaceBuffer(int32_t len, unsigned char* buf)
{
    if (len <= 0 || buf == nullptr)
    {
        trace::Logger::Warn("Unexpected 0/null buffer to ContinuousProfilerReadAllocationSamples");
        return 0;
    }
    std::vector<unsigned char>* to_use = nullptr;
    {
        std::lock_guard<std::mutex> guard(allocation_buffer_lock);
        to_use            = allocation_buffer;
        allocation_buffer = new std::vector<unsigned char>();
        allocation_buffer->reserve(kSamplesBufferDefaultSize);
    }
    if (to_use == nullptr)
    {
        return 0;
    }
    const size_t to_use_len = static_cast<int>(std::min(to_use->size(), static_cast<size_t>(len)));
    memcpy(buf, to_use->data(), to_use_len);
    delete to_use;
    return static_cast<int32_t>(to_use_len);
}

static int32_t SelectiveSamplingConsumeAndClearBuffer(int32_t len, unsigned char* buf)
{
    if (len <= 0 || buf == nullptr)
    {
        trace::Logger::Warn("Unexpected 0/null buffer to SelectiveSamplingConsumeAndClearBuffer");
        return 0;
    }

    std::lock_guard<std::mutex> guard(selective_sampling_buffer_lock);
    const size_t                to_use_len = std::min(selective_sampling_buffer.size(), static_cast<size_t>(len));

    if (to_use_len > 0)
    {
        memcpy(buf, selective_sampling_buffer.data(), to_use_len);
    }
    selective_sampling_buffer.clear();
    // A valid read also acknowledges an oversized batch that could not be buffered, so it must release
    // backpressure even when there are no bytes to return.
    selective_sampling_buffer_saturated = false;

    return static_cast<int32_t>(to_use_len);
}

namespace continuous_profiler
{

ClrAllocationSamplingSessionProvider::ClrAllocationSamplingSessionProvider(ICorProfilerInfo12* profilerInfo) noexcept
    : profilerInfo_(profilerInfo)
{
}

HRESULT ClrAllocationSamplingSessionProvider::StartAllocationSamplingSession(EVENTPIPE_SESSION* session) noexcept
{
    if (session == nullptr)
    {
        return E_POINTER;
    }

    *session = 0;
    if (profilerInfo_ == nullptr)
    {
        return E_NOINTERFACE;
    }

    COR_PRF_EVENTPIPE_PROVIDER_CONFIG sessionConfig[] = {{WStr("Microsoft-Windows-DotNETRuntime"),
                                                          0x1, // CLR_GC_KEYWORD
                                                          // documentation says AllocationTick is at info but it lies
                                                          COR_PRF_EVENTPIPE_VERBOSE, nullptr}};
    return profilerInfo_->EventPipeStartSession(1, sessionConfig, false, session);
}

HRESULT
ClrAllocationSamplingSessionProvider::StopAllocationSamplingSession(const EVENTPIPE_SESSION session) noexcept
{
    return profilerInfo_ == nullptr ? E_NOINTERFACE : profilerInfo_->EventPipeStopSession(session);
}

ContinuousProfiler::ContinuousProfiler(IAllocationSamplingSessionProvider& allocationSamplingSessionProvider) noexcept
    : allocationSamplingSessionProvider_(allocationSamplingSessionProvider)
{
}

/*
 * The thread samples buffer format is optimized for single-pass and efficient writing by the native sampling thread
 * (which
 * has paused the CLR)
 *
 * It uses a simple byte-opcode format with fairly standard binary encoding of values.  It is entirely positional but is
 * at least versioned
 * so that mismatched components (native writer and managed reader) will not emit nonsense.
 *
 * ints, shorts, and 64-bit longs are written in big-endian format; strings are written as 2-byte-length-prefixed
 * standard windows utf-16 strings
 *
 * I would write out the "spec" for this format here, but it essentially maps to the code
 * CPU batches start with 0x01, an int versionNumber and a long captureStartTimeInMillis. Selective batches start with
 * 0x0A, an int versionNumber and an int selectiveSamplingIntervalMilliseconds. The selective interval belongs to the
 * configuration snapshot used to capture that batch. CPU batches contain no selective sampling metadata.
 *
 * The bulk of the data is an (unknown length) array of frame strings, which are represented as coded strings in each
 * buffer.
 * Each used string is given a code (starting at 1) - using an old old inline trick, codes are introduced by writing the
 * code as a
 * negative number followed by the definition of the string (length-prefixed) that maps to that code.  Later uses of the
 * code
 * simply use the 2-byte (positive) code, meaning frequently used strings will take only 2 bytes apiece.  0 is reserved
 * for "end of list"
 * since the number of frames is not known up-front.
 *
 * Each buffer can be parsed/decoded independently; the codes and the LRU NameCache are not related.
 */

// defined op codes
constexpr auto kThreadSamplesStartBatch   = 0x01;
constexpr auto kThreadSamplesStartSample  = 0x02;
constexpr auto kThreadSamplesEndBatch     = 0x06;
constexpr auto kThreadSamplesFinalStats   = 0x07;
constexpr auto kAllocationSample          = 0x08;
constexpr auto kSelectedThreadSample      = 0x09;
constexpr auto kSelectedThreadsStartBatch = 0x0A;
constexpr auto kSelectedThreadsEndBatch   = 0x0B;

constexpr auto kCpuSamplesBufferVersion       = 2;
constexpr auto kSelectiveSamplesBufferVersion = 1;

constexpr FunctionIdentifier DefaultFunctionIdentifier = {0, 0, false};

ThreadSamplesBuffer::ThreadSamplesBuffer(std::vector<unsigned char>* buf) : buffer_(buf) {}
ThreadSamplesBuffer::~ThreadSamplesBuffer()
{
    buffer_ = nullptr; // specifically don't delete as this is done by RecordProduced/ConsumeOneThreadSample
}

#define CHECK_SAMPLES_BUFFER_LENGTH()                                                                                  \
    {                                                                                                                  \
        if (!CanWrite(1))                                                                                              \
        {                                                                                                              \
            return;                                                                                                    \
        }                                                                                                              \
    }

static uint64_t CurrentTimeMillis()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

void ThreadSamplesBuffer::StartBatch(const uint64_t timestampMilliseconds) const
{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteByte(kThreadSamplesStartBatch);
    WriteInt(kCpuSamplesBufferVersion);
    WriteUInt64(timestampMilliseconds == 0 ? CurrentTimeMillis() : timestampMilliseconds);
}

void ThreadSamplesBuffer::StartSelectedThreadsBatch(const uint32_t selectiveSamplingIntervalMilliseconds) const
{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteByte(kSelectedThreadsStartBatch);
    WriteInt(kSelectiveSamplesBufferVersion);
    WriteInt(static_cast<int32_t>(selectiveSamplingIntervalMilliseconds));
}

void ThreadSamplesBuffer::EndSelectedThreadsBatch() const
{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteByte(kSelectedThreadsEndBatch);
}

void ThreadSamplesBuffer::WriteSpanContext(const thread_span_context& span_context) const
{
    WriteUInt64(span_context.trace_context_.trace_id_high_);
    WriteUInt64(span_context.trace_context_.trace_id_low_);
    WriteUInt64(span_context.span_id_);
}

void ThreadSamplesBuffer::StartSample(const ThreadState* state, const thread_span_context& span_context) const
{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteByte(kThreadSamplesStartSample);
    WriteString(state->thread_name_);
    WriteSpanContext(span_context);
    // Feature possibilities: (managed/native) thread priority, cpu/wait times, etc.
}

void ThreadSamplesBuffer::StartSampleForSelectedThread(const ThreadState*         state,
                                                       const thread_span_context& span_context,
                                                       const uint64_t             timestampMilliseconds) const
{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteByte(kSelectedThreadSample);
    WriteUInt64(timestampMilliseconds == 0 ? CurrentTimeMillis() : timestampMilliseconds);
    WriteString(state->thread_name_);
    WriteSpanContext(span_context);
}

void ThreadSamplesBuffer::AllocationSample(uint64_t                   allocSize,
                                           const WCHAR*               allocType,
                                           size_t                     allocTypeCharLen,
                                           ThreadID                   id,
                                           const ThreadState*         state,
                                           const thread_span_context& span_context) const

{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteByte(kAllocationSample);
    WriteCurrentTimeMillis();
    WriteUInt64(allocSize);
    WriteString(allocType, allocTypeCharLen);
    WriteString(state->thread_name_);
    WriteSpanContext(span_context);
}

void ThreadSamplesBuffer::RecordFrame(const FunctionIdentifier& fid, const trace::WSTRING& frame)
{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteCodedFrameString(fid, frame);
}
void ThreadSamplesBuffer::EndSample() const
{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteShort(0);
}
void ThreadSamplesBuffer::EndBatch() const
{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteByte(kThreadSamplesEndBatch);
}
void ThreadSamplesBuffer::WriteFinalStats(const SamplingStatistics& stats) const
{
    CHECK_SAMPLES_BUFFER_LENGTH()
    WriteByte(kThreadSamplesFinalStats);
    WriteInt(stats.micros_suspended);
    WriteInt(stats.num_threads);
    WriteInt(stats.total_frames);
    WriteInt(stats.name_cache_misses);
}

void ThreadSamplesBuffer::WriteCodedFrameString(const FunctionIdentifier& fid, const trace::WSTRING& str)
{
    const auto found = codes_.find(fid);
    if (found != codes_.end())
    {
        WriteShort(static_cast<int16_t>(found->second));
    }
    else
    {
        const int code = static_cast<int>(codes_.size()) + 1;
        if (codes_.size() + 1 < kMaxCodesPerBuffer)
        {
            codes_[fid] = code;
        }
        WriteShort(static_cast<int16_t>(-code)); // note negative sign indicating definition of code
        WriteString(str);
    }
}
bool ThreadSamplesBuffer::CanWrite(const size_t byteCount) const noexcept
{
    const auto maximumSize = static_cast<size_t>(kSamplesBufferMaximumSize);
    if (overflowed_ || buffer_ == nullptr || buffer_->size() > maximumSize || byteCount > maximumSize - buffer_->size())
    {
        overflowed_ = true;
        return false;
    }
    return true;
}

bool ThreadSamplesBuffer::IsOverflowed() const noexcept
{
    return overflowed_;
}

void ThreadSamplesBuffer::WriteShort(int16_t val) const
{
    if (!CanWrite(sizeof(val)))
    {
        return;
    }
    buffer_->push_back(((val >> 8) & 0xFF));
    buffer_->push_back(val & 0xFF);
}
void ThreadSamplesBuffer::WriteInt(int32_t val) const
{
    if (!CanWrite(sizeof(val)))
    {
        return;
    }
    buffer_->push_back(((val >> 24) & 0xFF));
    buffer_->push_back(((val >> 16) & 0xFF));
    buffer_->push_back(((val >> 8) & 0xFF));
    buffer_->push_back(val & 0xFF);
}

void ThreadSamplesBuffer::WriteString(const WCHAR* s, size_t charLen) const
{
    // limit strings to a max length overall; this prevents (e.g.) thread names or
    // any other miscellaneous strings that come along from blowing things out
    const short used_len  = static_cast<short>(std::min(charLen, static_cast<size_t>(kMaxStringLength)));
    const auto  byteCount = sizeof(used_len) + static_cast<size_t>(used_len) * sizeof(WCHAR);
    if (!CanWrite(byteCount))
    {
        return;
    }
    WriteShort(used_len);
    // odd bit of casting since we're copying bytes, not wchars
    const auto str_begin = reinterpret_cast<const unsigned char*>(s);
    // possible endian-ness assumption here; unclear how the managed layer would decode on big endian platforms
    buffer_->insert(buffer_->end(), str_begin, str_begin + used_len * 2);
}

void ThreadSamplesBuffer::WriteString(const trace::WSTRING& str) const
{
    WriteString(str.c_str(), str.length());
}
void ThreadSamplesBuffer::WriteByte(unsigned char b) const
{
    if (!CanWrite(sizeof(b)))
    {
        return;
    }
    buffer_->push_back(b);
}
void ThreadSamplesBuffer::WriteUInt64(uint64_t val) const
{
    if (!CanWrite(sizeof(val)))
    {
        return;
    }
    buffer_->push_back(((val >> 56) & 0xFF));
    buffer_->push_back(((val >> 48) & 0xFF));
    buffer_->push_back(((val >> 40) & 0xFF));
    buffer_->push_back(((val >> 32) & 0xFF));
    buffer_->push_back(((val >> 24) & 0xFF));
    buffer_->push_back(((val >> 16) & 0xFF));
    buffer_->push_back(((val >> 8) & 0xFF));
    buffer_->push_back(val & 0xFF);
}

void ThreadSamplesBuffer::WriteCurrentTimeMillis() const
{
    WriteUInt64(CurrentTimeMillis());
}

void ThreadSpanContextMap::Remove(const thread_span_context& spanContext)
{
    for (auto it = thread_span_context_map.begin(); it != thread_span_context_map.end();)
    {
        if (it->second == spanContext)
        {
            it = thread_span_context_map.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void ThreadSpanContextMap::Remove(ThreadID threadId)
{
    thread_span_context_map.erase(threadId);
}

std::unordered_map<ThreadID, thread_span_context>::const_iterator ThreadSpanContextMap::begin() const
{
    return thread_span_context_map.begin();
}

std::unordered_map<ThreadID, thread_span_context>::const_iterator ThreadSpanContextMap::end() const
{
    return thread_span_context_map.end();
}

void ThreadSpanContextMap::Put(ThreadID threadId, const thread_span_context& currentSpanContext)
{
    thread_span_context_map[threadId] = currentSpanContext;
}

std::optional<thread_span_context> ThreadSpanContextMap::GetContext(ThreadID threadId)
{
    const auto iterator = thread_span_context_map.find(threadId);
    if (iterator == thread_span_context_map.end())
    {
        return std::nullopt;
    }
    return iterator->second;
}

NamingHelper::NamingHelper()
    : function_name_cache_(kMaxFunctionNameCacheSize, nullptr)
    , function_identifier_cache_(kVolatileFunctionIdentifierCacheSize, DefaultFunctionIdentifier)
{
}

void ContinuousProfiler::AllocateBuffer()
{
    auto bytes = new std::vector<unsigned char>();
    bytes->reserve(kSamplesBufferDefaultSize);
    cur_cpu_writer_ = new ThreadSamplesBuffer(bytes);
}

void ContinuousProfiler::PublishBuffer(const uint32_t samplingInterval)
{
    // This is the continuous-sampling publication boundary. Admission is the linearization point: shutdown may allow
    // an already-admitted publication to finish, but no publication admitted after the terminal close can enter.
    continuous_profiler::ShutdownAdmission admission;
    if (!admission || IsShutdownRequested() || cur_cpu_writer_->IsOverflowed())
    {
        delete cur_cpu_writer_->buffer_;
    }
    else
    {
        ThreadSamplingRecordProducedThreadSample(cur_cpu_writer_->buffer_, samplingInterval);
    }
    delete cur_cpu_writer_;
    cur_cpu_writer_ = nullptr;
    stats_          = SamplingStatistics();
}

void NamingHelper::ClearFunctionIdentifierCache()
{
    function_identifier_cache_.Clear();
}

[[nodiscard]] FunctionIdentifier NamingHelper::ResolveManagedFunctionIdentifier(
    const FunctionID func_id, const COR_PRF_FRAME_INFO frame_info) const
{
    if (func_id == 0)
    {
        constexpr auto zero_valid_function_identifier = FunctionIdentifier{0, 0, true};
        return zero_valid_function_identifier;
    }
    ModuleID      module_id      = 0;
    mdToken       function_token = 0;
    const HRESULT hr =
        info7_->GetFunctionInfo2(func_id, frame_info, nullptr, &module_id, &function_token, 0, nullptr, nullptr);
    if (FAILED(hr))
    {
        trace::Logger::Debug("GetFunctionInfo2 failed. HRESULT=0x", std::setfill('0'), std::setw(8), std::hex, hr);
        return FunctionIdentifier::ManagedInvalid();
    }

    return FunctionIdentifier::Managed(function_token, module_id, true);
}

void NamingHelper::GetFunctionName(FunctionIdentifier function_identifier, trace::WSTRING& result) const
{
    constexpr auto unknown_list_of_arguments = WStr("(unknown)");
    constexpr auto unknown_function_name     = WStr("Unknown(unknown)");

    if (!function_identifier.is_valid)
    {
        result.append(unknown_function_name);
        return;
    }
    if (function_identifier.function_token == 0)
    {
        constexpr auto unknown_native_function_name = WStr("Unknown_Native_Function(unknown)");
        result.append(unknown_native_function_name);
        return;
    }
    ComPtr<IUnknown> metadata_import_unknown;
    HRESULT          hr = info7_->GetModuleMetaData(function_identifier.module_id, ofRead, IID_IMetaDataImport2,
                                                    metadata_import_unknown.GetAddressOf());
    if (hr != S_OK)
    {
        trace::Logger::Debug("GetModuleMetaData failed. HRESULT=0x", std::setfill('0'), std::setw(8), std::hex, hr);
        result.append(unknown_function_name);
        return;
    }
    auto       metadata_import = metadata_import_unknown.As<IMetaDataImport2>(IID_IMetaDataImport2);
    const auto function_info   = GetFunctionInfo(metadata_import, function_identifier.function_token);

    if (!function_info.IsValid())
    {
        trace::Logger::Debug("GetFunctionInfo failed. HRESULT=0x", std::setfill('0'), std::setw(8), std::hex, hr);
        result.append(unknown_function_name);
        return;
    }

    result.append(function_info.type.name);
    result.append(name_separator);
    result.append(function_info.name);

    HCORENUM       function_gen_params_enum = nullptr;
    HCORENUM       class_gen_params_enum    = nullptr;
    mdGenericParam function_generic_params[kGenericParamsMaxLen]{};
    mdGenericParam class_generic_params[kGenericParamsMaxLen]{};
    ULONG          function_gen_params_count = 0;
    ULONG          class_gen_params_count    = 0;

    mdTypeDef class_token = function_info.type.id;

    hr = metadata_import->EnumGenericParams(&class_gen_params_enum, class_token, class_generic_params,
                                            kGenericParamsMaxLen, &class_gen_params_count);
    metadata_import->CloseEnum(class_gen_params_enum);
    if (FAILED(hr))
    {
        trace::Logger::Debug("Class generic parameters enumeration failed. HRESULT=0x", std::setfill('0'), std::setw(8),
                             std::hex, hr);
        result.append(unknown_list_of_arguments);
        return;
    }

    hr = metadata_import->EnumGenericParams(&function_gen_params_enum, function_identifier.function_token,
                                            function_generic_params, kGenericParamsMaxLen, &function_gen_params_count);
    metadata_import->CloseEnum(function_gen_params_enum);
    if (FAILED(hr))
    {
        trace::Logger::Debug("Method generic parameters enumeration failed. HRESULT=0x", std::setfill('0'),
                             std::setw(8), std::hex, hr);
        result.append(unknown_list_of_arguments);
        return;
    }

    if (function_gen_params_count > 0)
    {
        result.append(kGenericParamsOpeningBrace);
        for (ULONG i = 0; i < function_gen_params_count; ++i)
        {
            if (i != 0)
            {
                result.append(kParamsSeparator);
            }

            WCHAR param_type_name[kParamNameMaxLen]{};
            ULONG pch_name = 0;
            hr = metadata_import->GetGenericParamProps(function_generic_params[i], nullptr, nullptr, nullptr, nullptr,
                                                       param_type_name, kParamNameMaxLen, &pch_name);
            if (FAILED(hr))
            {
                trace::Logger::Debug("GetGenericParamProps failed. HRESULT=0x", std::setfill('0'), std::setw(8),
                                     std::hex, hr);
                result.append(kUnknown);
            }
            else
            {
                result.append(param_type_name);
            }
        }
        result.append(kGenericParamsClosingBrace);
    }

    // try to list arguments type
    FunctionMethodSignature function_method_signature = function_info.method_signature;
    hr                                                = function_method_signature.TryParse();
    if (FAILED(hr))
    {
        result.append(unknown_list_of_arguments);
        trace::Logger::Debug("FunctionMethodSignature parsing failed. HRESULT=0x", std::setfill('0'), std::setw(8),
                             std::hex, hr);
    }
    else
    {
        const auto& arguments = function_method_signature.GetMethodArguments();
        result.append(kFunctionParamsOpeningBrace);
        for (ULONG i = 0; i < arguments.size(); i++)
        {
            if (i != 0)
            {
                result.append(kParamsSeparator);
            }

            result.append(arguments[i].GetTypeTokName(metadata_import, class_generic_params, function_generic_params));
        }
        result.append(kFunctionParamsClosingBrace);
    }
}

trace::WSTRING* NamingHelper::Lookup(const FunctionIdentifier& function_identifier, SamplingStatistics& stats)
{
    trace::WSTRING* answer = function_name_cache_.Get(function_identifier);
    if (answer != nullptr)
    {
        return answer;
    }
    stats.name_cache_misses++;
    auto owned = std::make_unique<trace::WSTRING>();

    if (stackWalker_ && function_identifier.IsNative())
    {
        if (auto hr = stackWalker_->ResolveNativeSymbolName(function_identifier.native_ip, *owned); hr != S_OK)
        {
            // Cache a per-key copy of the unknown sentinel so repeated lookups
            // of the same unresolved IP are O(1) and avoid re-entering the resolver.
            owned->assign(WStr("Unknown_Native_Function(unknown)"));
        }
    }
    else
    {
        this->GetFunctionName(function_identifier, *owned);
    }
    // Put is not going to return the same pointer if there is an eviction, so we can safely release and delete any
    // evicted entry without worrying about ownership issues
    trace::WSTRING* raw     = owned.release();
    trace::WSTRING* evicted = function_name_cache_.Put(function_identifier, raw);
    delete evicted; // may be nullptr (no eviction) or a stale LRU entry; never raw
    return raw;
}

FunctionIdentifier NamingHelper::LookupManagedFunction(const FunctionID functionId, const COR_PRF_FRAME_INFO frameInfo)
{
    const FunctionIdentifierResolveArgs cacheKey         = {functionId};
    const auto                          cachedIdentifier = function_identifier_cache_.Get(cacheKey);
    if (cachedIdentifier.is_valid)
    {
        return cachedIdentifier;
    }
    const auto resolvedIdentifier = this->ResolveManagedFunctionIdentifier(cacheKey.function_id, frameInfo);
    function_identifier_cache_.Put(cacheKey, resolvedIdentifier);
    return resolvedIdentifier;
}

constexpr size_t kInitialStackFrameCapacity = 80;

static bool TryReserveStackFrame(std::vector<FunctionIdentifier>& buffer, const size_t maximumCapacity)
{
    if (buffer.size() >= ThreadStacksBuffer::MaximumFramesPerStack)
    {
        return false;
    }
    if (buffer.size() < buffer.capacity())
    {
        return true;
    }

    const auto boundedCapacity = std::min(ThreadStacksBuffer::MaximumFramesPerStack, maximumCapacity);
    const auto nextCapacity    = std::min(boundedCapacity, std::max(kInitialStackFrameCapacity, buffer.capacity() * 2));
    if (nextCapacity <= buffer.capacity())
    {
        return false;
    }

    // Growth temporarily owns both buffers; the extra storage is bounded by one stack.
    std::vector<FunctionIdentifier> expanded;
    expanded.reserve(nextCapacity);
    // reserve() may provide more capacity than requested. Charge actual capacity before accepting the buffer.
    if (expanded.capacity() > boundedCapacity)
    {
        return false;
    }
    expanded.insert(expanded.end(), buffer.begin(), buffer.end());
    buffer.swap(expanded);
    return true;
}

ThreadStacksBuffer::ThreadStacksBuffer()
{
    stacks_.reserve(50);
}

std::vector<FunctionIdentifier>* ThreadStacksBuffer::TryPrepareFrame(const ThreadID threadId)
{
    // Stack walkers normally deliver one thread's frames together. Cache the vector object,
    // whose address remains stable when its frame storage grows.
    if (cachedStack_ == nullptr || cachedThread_ != threadId)
    {
        const auto found = stacks_.find(threadId);
        if (found == stacks_.end())
        {
            return nullptr;
        }
        cachedThread_ = threadId;
        cachedStack_  = &found->second;
    }

    auto& buffer = *cachedStack_;
    // All accepted capacities are bounded by MaximumFramesPerStack. Only growth needs budget accounting.
    if (buffer.size() < buffer.capacity())
    {
        return cachedStack_;
    }

    const auto previousCapacity = buffer.capacity();
    if (!TryReserveStackFrame(buffer, previousCapacity + MaximumFrameCapacity - frameCapacity_))
    {
        return nullptr;
    }
    frameCapacity_ += buffer.capacity() - previousCapacity;
    return cachedStack_;
}

const std::unordered_map<ThreadID, std::vector<FunctionIdentifier>>& ThreadStacksBuffer::Stacks() const noexcept
{
    return stacks_;
}

void ThreadStacksBuffer::PrepareForCapture(const std::unordered_set<ThreadID>& activeThreads)
{
    cachedStack_ = nullptr;
    for (auto entry = stacks_.begin(); entry != stacks_.end();)
    {
        // An interrupted reservation can leave an empty entry. Retry it as a new thread below.
        if (entry->second.capacity() == 0 || activeThreads.find(entry->first) == activeThreads.end())
        {
            frameCapacity_ -= entry->second.capacity();
            entry = stacks_.erase(entry);
        }
        else
        {
            ++entry;
        }
    }

    const auto threadCount     = std::min(activeThreads.size(), MaximumThreads);
    const auto initialCapacity = threadCount == 0
                                     ? kInitialStackFrameCapacity
                                     : std::min(kInitialStackFrameCapacity, MaximumFrameCapacity / threadCount);
    const auto missingThreads  = threadCount - stacks_.size();
    if (missingThreads * initialCapacity > MaximumFrameCapacity - frameCapacity_)
    {
        // Reclaim oversized cached storage only when it would prevent admitting more threads.
        // No sample is being read here; Reset has already cleared the preceding capture.
        for (auto& [_, buffer] : stacks_)
        {
            if (buffer.capacity() > initialCapacity)
            {
                frameCapacity_ -= buffer.capacity();
                std::vector<FunctionIdentifier>().swap(buffer);
            }
        }
    }

    // Reserve fairly across the cohort, outside suspension. A large thread set must not
    // exhaust the budget through a fixed 80-frame reservation for each thread.
    for (const auto threadId : activeThreads)
    {
        auto found = stacks_.find(threadId);
        if (found == stacks_.end())
        {
            if (stacks_.size() >= MaximumThreads || frameCapacity_ >= MaximumFrameCapacity)
            {
                continue;
            }
            found = stacks_.try_emplace(threadId).first;
        }

        auto& buffer = found->second;
        if (buffer.capacity() == 0 &&
            TryReserveStackFrame(buffer, std::min(initialCapacity, MaximumFrameCapacity - frameCapacity_)))
        {
            frameCapacity_ += buffer.capacity();
        }
    }
}

void ThreadStacksBuffer::Reset()
{
    for (auto& [_, buffer] : stacks_)
    {
        buffer.clear();
    }
}

void ThreadStacksBuffer::Clear() noexcept
{
    stacks_.clear();
    frameCapacity_ = 0;
    cachedStack_   = nullptr;
}

static void RecordManagedFrame(ContinuousProfiler*              prof,
                               const FunctionID                 functionId,
                               std::vector<FunctionIdentifier>& buffer)
{
    prof->stats_.total_frames++;
    buffer.push_back(prof->helper.LookupManagedFunction(functionId, 0));
}

// Allocation snapshots pass one context pointer through the CLR callback.
struct DoStackSnapshotParams
{
    ContinuousProfiler*              prof;
    std::vector<FunctionIdentifier>* buffer;
    ShutdownToken                    shutdownToken;
    DoStackSnapshotParams(ContinuousProfiler* p, std::vector<FunctionIdentifier>* b, ShutdownToken token)
        : prof(p), buffer(b), shutdownToken(token)
    {
    }
};

static HRESULT __stdcall HandleStackFrame(_In_ FunctionID         func_id,
                                          _In_ UINT_PTR           ip,
                                          _In_ COR_PRF_FRAME_INFO frame_info,
                                          _In_ ULONG32            context_size,
                                          _In_ BYTE               context[],
                                          _In_ void*              client_data)
{
    const auto params = static_cast<DoStackSnapshotParams*>(client_data);
    if (params->shutdownToken.IsCancellationRequested())
    {
        return S_FALSE;
    }

    // A full buffer truncates the sample. S_FALSE would cancel and discard the whole capture.
    if (!TryReserveStackFrame(*params->buffer, ThreadStacksBuffer::MaximumFramesPerStack))
    {
        return S_OK;
    }

    RecordManagedFrame(params->prof, func_id, *params->buffer);
    return S_OK;
}

[[nodiscard]] static SamplingType GetNextSamplingType(const ThreadSamplingConfiguration& configuration,
                                                      const unsigned int                 iteration)
{
    if (!configuration.SelectiveEnabled())
    {
        return SamplingType::Continuous;
    }

    if (!configuration.CpuEnabled())
    {
        return SamplingType::SelectedThreads;
    }

    // If both enabled, depends on iteration.
    // Every nth iteration is a sampling of all the threads.
    // N is a ratio of standard (continuos) sampling interval and selective sampling interval.
    // Selective sampling is expected to be much more frequent, e.g. every 20ms compared to 10s for continuous
    // profiling.
    const unsigned ratio =
        configuration.cpuSamplingIntervalMilliseconds / configuration.selectiveSamplingIntervalMilliseconds;
    if (iteration != ratio)
    {
        return SamplingType::SelectedThreads;
    }

    return SamplingType::Continuous;
}

bool CaptureFunctionIdentifiersForThreads(ContinuousProfiler*                 prof,
                                          ICorProfilerInfo7*                  info7,
                                          const std::unordered_set<ThreadID>& selectedThreads,
                                          ThreadStacksBuffer&                 threadStacksBuffer,
                                          SamplingType                        samplingType)
{
    const auto shutdownToken = prof->GetShutdownToken();
    prof->helper.ClearFunctionIdentifierCache();

    if (shutdownToken.IsCancellationRequested())
    {
        threadStacksBuffer.Clear();
        return false;
    }

    // Evict stale caches and prepare bounded initial storage before suspension.
    threadStacksBuffer.PrepareForCapture(selectedThreads);

    if (auto stackWalker = prof->GetStackWalker())
    {
        auto frameProcessor = [&threadStacksBuffer, prof,
                               shutdownToken](continuous_profiler::CapturedFrame* frame) -> HRESULT
        {
            if (shutdownToken.IsCancellationRequested())
            {
                return S_FALSE;
            }

            auto* buffer = threadStacksBuffer.TryPrepareFrame(frame->threadId);
            if (buffer == nullptr)
            {
                return S_OK;
            }
            if (frame->isUnmanagedFrame && frame->functionId == 0 && frame->instructionPointer != 0)
            {
                // Record IP for symbol resolution
                prof->stats_.total_frames++;
                buffer->push_back(FunctionIdentifier::Native(frame->instructionPointer));
            }
            else
            {
                // TryPrepareFrame already checked both limits; allocation snapshots use the CLR callback above.
                RecordManagedFrame(prof, frame->functionId, *buffer);
            }
            return shutdownToken.IsCancellationRequested() ? S_FALSE : S_OK;
        };

        continuous_profiler::StackCaptureRequest request{frameProcessor, samplingType};
        const auto                               captureResult = stackWalker->CaptureStacks(selectedThreads, &request);
        if (captureResult == S_FALSE || shutdownToken.IsCancellationRequested())
        {
            threadStacksBuffer.Clear();
            return false;
        }
    }

    return true;
}

static std::unordered_set<ThreadID> EnumerateThreads(ICorProfilerInfo7* info7)
{
    std::unordered_set<ThreadID> threads;

    ComPtr<ICorProfilerThreadEnum> thread_enum;
    HRESULT                        hr = info7->EnumThreads(thread_enum.GetAddressOf());
    if (FAILED(hr))
    {
        trace::Logger::Debug("Could not EnumThreads. HRESULT=0x", std::setfill('0'), std::setw(8), std::hex, hr);
        return threads;
    }

    ULONG    num_returned = 0;
    ThreadID thread_id;
    while ((hr = thread_enum->Next(1, &thread_id, &num_returned)) == S_OK)
    {
        threads.insert(thread_id);
    }
    return threads;
}

static void ResolveFrames(ContinuousProfiler*                    prof,
                          const std::vector<FunctionIdentifier>& threadStack,
                          ThreadSamplesBuffer&                   buffer)
{
    for (const auto& functionIdentifier : threadStack)
    {
        const trace::WSTRING* name = prof->helper.Lookup(functionIdentifier, prof->stats_);
        // This is where line numbers could be calculated
        buffer.RecordFrame(functionIdentifier, *name);
    }
}

static ThreadState* GetThreadState(const std::unordered_map<ThreadID, ThreadState*>& managed_tid_to_state_,
                                   ThreadID                                          thread_id)
{
    static ThreadState UnknownThreadState;
    auto               found = managed_tid_to_state_.find(thread_id);

    const bool threadStateValid = found != managed_tid_to_state_.end() && found->second != nullptr;

    return threadStateValid ? found->second : &UnknownThreadState;
}

static thread_span_context GetContext(ThreadID threadId)
{
    auto retrievedContext = thread_span_context_map.GetContext(threadId);
    return retrievedContext.has_value() ? retrievedContext.value() : thread_span_context{};
}

static void ResolveSymbolsAndPublishBufferForAllThreads(
    ContinuousProfiler*                                                  prof,
    const std::unordered_map<ThreadID, std::vector<FunctionIdentifier>>& threadStacks,
    const uint32_t                                                       samplingInterval,
    const uint64_t                                                       timestampMilliseconds)
{
    prof->AllocateBuffer();
    prof->cur_cpu_writer_->StartBatch(timestampMilliseconds);

    for (const auto& [threadId, threadStack] : threadStacks)
    {
        if (threadStack.empty())
        {
            continue;
        }

        thread_span_context spanContext = GetContext(threadId);
        const auto          threadState = GetThreadState(prof->managed_tid_to_state_, threadId);

        prof->cur_cpu_writer_->StartSample(threadState, spanContext);

        ResolveFrames(prof, threadStack, *prof->cur_cpu_writer_);
        prof->cur_cpu_writer_->EndSample();
    }
    prof->cur_cpu_writer_->EndBatch();

    prof->cur_cpu_writer_->WriteFinalStats(prof->stats_);

    prof->PublishBuffer(samplingInterval);
}

static void ResolveSymbolsAndPublishBufferForSelectedThreads(
    ContinuousProfiler*                                                  prof,
    const std::unordered_map<ThreadID, std::vector<FunctionIdentifier>>& threadStacks,
    const uint32_t                                                       selectiveSamplingInterval,
    const uint64_t                                                       timestampMilliseconds)
{
    std::vector<unsigned char> localBytes;
    ThreadSamplesBuffer        localBuf(&localBytes);

    localBuf.StartSelectedThreadsBatch(selectiveSamplingInterval);
    for (const auto& [threadId, threadStack] : threadStacks)
    {
        if (threadStack.empty() || selective_sampling_thread_buffer.count(threadId) == 0)
        {
            continue;
        }

        thread_span_context spanContext = GetContext(threadId);
        const auto          threadState = GetThreadState(prof->managed_tid_to_state_, threadId);

        localBuf.StartSampleForSelectedThread(threadState, spanContext, timestampMilliseconds);
        ResolveFrames(prof, threadStack, localBuf);
        localBuf.EndSample();
    }
    localBuf.EndSelectedThreadsBatch();

    if (prof->IsShutdownRequested() || localBuf.IsOverflowed())
    {
        return;
    }

    continuous_profiler::ShutdownAdmission admission;
    if (!admission)
    {
        return;
    }

    // This is the selected-thread publication boundary.
    // TODO: write out stats
    SelectiveSamplingRecordProducedThreadSample(static_cast<int32_t>(localBytes.size()), localBytes.data());
}

bool TryAddSelectiveSamplingTrace(const trace_context& context, const std::chrono::steady_clock::time_point now)
{
    std::lock_guard<std::mutex> selective_sampling_guard(selective_sampling_lock);

    if (selective_sampling_trace_map.size() >= kSelectiveSamplingMaxTraces)
    {
        return false;
    }

    const auto deadline = now + std::chrono::minutes(kSelectiveSamplingMaxAgeMinutes);
    selective_sampling_trace_map[context] =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline.time_since_epoch()).count();
    return true;
}

void RemoveSelectiveSamplingTrace(const trace_context& context)
{
    std::lock_guard<std::mutex> selective_sampling_guard(selective_sampling_lock);
    selective_sampling_trace_map.erase(context);
}

static bool HasActiveSelectiveSamplingEntries(ContinuousProfiler* prof, const std::chrono::steady_clock::time_point now)
{
    std::lock_guard<std::mutex> selective_sampling_guard(selective_sampling_lock);

    if (prof->nextOutdatedEntriesScan_ <= now)
    {
        auto nextScan = now + std::chrono::minutes(kSelectiveSamplingMaxAgeMinutes);
        // Remove entries queued more than kSelectiveSamplingMaxAgeMinutes minutes ago.
        for (auto it = selective_sampling_trace_map.begin(); it != selective_sampling_trace_map.end();)
        {
            const auto deadline =
                std::chrono::time_point<std::chrono::steady_clock>(std::chrono::milliseconds(it->second));
            if (now >= deadline)
            {
                trace::Logger::Warn("SelectiveSampling: removing outdated entry for trace {",
                                    "traceIdHigh: ", it->first.trace_id_high_,
                                    ", traceIdLow: ", it->first.trace_id_low_, "} because it was enqueued more than ",
                                    kSelectiveSamplingMaxAgeMinutes, " minutes ago");
                it = selective_sampling_trace_map.erase(it);
            }
            else
            {
                if (deadline < nextScan)
                {
                    nextScan = deadline;
                }
                ++it;
            }
        }
        prof->nextOutdatedEntriesScan_ = nextScan;
    }

    return !selective_sampling_trace_map.empty();
}

bool TryPrepareSelectedThreadSampling(ContinuousProfiler* prof, const std::chrono::steady_clock::time_point now)
{
    const bool shouldProduceThreadSample         = SelectiveSamplingShouldProduceThreadSample();
    const bool hasActiveSelectiveSamplingEntries = HasActiveSelectiveSamplingEntries(prof, now);
    return shouldProduceThreadSample && hasActiveSelectiveSamplingEntries;
}

// The implementation will suspend CLR for
// .net and use thread suspension for netfx
void CaptureSamples(ContinuousProfiler*                prof,
                    ICorProfilerInfo7*                 info7,
                    const SamplingType                 samplingType,
                    ThreadStacksBuffer&                threadStacksBuffer,
                    const ThreadSamplingConfiguration& configuration)
{
    const bool cpuDue     = samplingType == SamplingType::Continuous && configuration.CpuEnabled();
    const bool publishCpu = cpuDue && ThreadSamplingShouldProduceThreadSample();
    bool       publishSelective =
        configuration.SelectiveEnabled() && TryPrepareSelectedThreadSampling(prof, std::chrono::steady_clock::now());
    if (cpuDue && !publishCpu)
    {
        trace::Logger::Warn(
            "Skipping a CPU sample period, buffers are full. ** THIS WILL RESULT IN LOSS OF PROFILING DATA **");
    }
    if (!publishCpu && !publishSelective)
    {
        return;
    }

    // before trying to suspend the runtime, acquire exclusive lock
    // it's not safe to try to suspend the runtime after other locks are acquired
    // if there is application thread in the middle of AllocationTick
    std::unique_lock<std::shared_mutex> unique_lock(profiling_lock);

    // These locks are in use by managed threads; Acquire locks before suspending the runtime to prevent deadlock
    // Any of these can be in use by random app/clr threads, but this is the only
    // place that acquires more than one lock at a time.
    std::lock_guard<std::mutex> thread_state_guard(prof->thread_state_lock_);
    std::lock_guard<std::mutex> span_context_guard(thread_span_context_lock);
    std::lock_guard<std::mutex> name_cache_guard(name_cache_lock);

    // Selective sampling lock
    std::lock_guard<std::mutex> selective_sampling_guard(selective_sampling_lock);

    if (prof->IsShutdownRequested())
    {
        return;
    }
    // Checks to avoid unnecessary suspends.
    if (publishSelective)
    {
        selective_sampling_thread_buffer.clear();
        for (auto& [threadId, spanContext] : thread_span_context_map)
        {
            if (selective_sampling_trace_map.find(spanContext.trace_context_) != selective_sampling_trace_map.end())
            {
                selective_sampling_thread_buffer.insert(threadId);
            }
        }

        publishSelective = !selective_sampling_thread_buffer.empty();
    }
    if (!publishCpu && !publishSelective)
    {
        return;
    }

    prof->stats_ = SamplingStatistics();

    const auto start = std::chrono::steady_clock::now();
    // Both logical outputs describe the same capture, including its timestamp and configuration snapshot.
    const auto timestampMilliseconds = CurrentTimeMillis();

    try
    {

        if (publishCpu)
        {
            auto allThreads = EnumerateThreads(info7);
            if (!CaptureFunctionIdentifiersForThreads(prof, info7, allThreads, threadStacksBuffer))
            {
                return;
            }
        }
        else
        {
            if (!CaptureFunctionIdentifiersForThreads(prof, info7, selective_sampling_thread_buffer, threadStacksBuffer,
                                                      SamplingType::SelectedThreads))
            {
                return;
            }
        }
    }
    catch (const std::exception& e)
    {
        trace::Logger::Warn("Could not capture thread samples: ", e.what());
    }
    catch (...)
    {
        trace::Logger::Warn("Could not capture thread sample for unknown reasons");
    }

    const auto end            = std::chrono::steady_clock::now();
    const auto elapsed_micros = std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();

    prof->stats_.micros_suspended = static_cast<int>(elapsed_micros);

    const auto&  threadStacks  = threadStacksBuffer.Stacks();
    const size_t nonEmptyCount = std::count_if(threadStacks.begin(), threadStacks.end(),
                                               [](const std::pair<const ThreadID, std::vector<FunctionIdentifier>>& v)
                                               { return !v.second.empty(); });

    // Return early if all the buckets are empty
    if (nonEmptyCount == 0)
    {
        return;
    }

    prof->stats_.num_threads = static_cast<int>(nonEmptyCount);

    if (prof->IsShutdownRequested())
    {
        threadStacksBuffer.Clear();
        return;
    }

    if (publishCpu)
    {
        ResolveSymbolsAndPublishBufferForAllThreads(prof, threadStacks, configuration.cpuSamplingIntervalMilliseconds,
                                                    timestampMilliseconds);
    }
    if (publishSelective)
    {
        ResolveSymbolsAndPublishBufferForSelectedThreads(prof, threadStacks,
                                                         configuration.selectiveSamplingIntervalMilliseconds,
                                                         timestampMilliseconds);
    }
}

static bool ShouldTrackIterations(const ThreadSamplingConfiguration& configuration)
{
    return configuration.BothEnabled();
}

void ContinuousProfiler::SamplingThreadMainCore(ContinuousProfiler*    prof,
                                                ShutdownToken          shutdownToken,
                                                std::promise<HRESULT>& initializationResult,
                                                bool&                  initializationResultPublished)
{
    ICorProfilerInfo7* info7 = prof->info7;

    HRESULT initializeCurrentThreadResult;
    if (shutdownToken.IsCancellationRequested())
    {
        initializeCurrentThreadResult = E_ABORT;
    }
    else if (info7 == nullptr)
    {
        initializeCurrentThreadResult = E_NOINTERFACE;
    }
    else
    {
        initializeCurrentThreadResult = info7->InitializeCurrentThread();
    }
    if (FAILED(initializeCurrentThreadResult))
    {
        initializationResult.set_value(initializeCurrentThreadResult);
        initializationResultPublished = true;
        return;
    }

    // Construct the bounded cache before publishing readiness; its initial bucket reservation may allocate.
    ThreadStacksBuffer          threadStacksBuffer;
    unsigned int                iteration     = 0;
    ThreadSamplingConfiguration configuration = prof->PullThreadSamplingConfiguration();
    initializationResult.set_value(initializeCurrentThreadResult);
    initializationResultPublished = true;

    while (!shutdownToken.IsCancellationRequested())
    {
        // CaptureSamples has unwound all suspension guards and released its
        // locks. Park here before scheduling another cohort or enumerating targets.
        if (auto* walker = prof->GetStackWalker(); walker != nullptr && !walker->WaitForCaptureReady())
        {
            if (!shutdownToken.IsCancellationRequested())
                prof->MarkThreadSamplingWorkerFailed();
            return;
        }

        const auto previousConfigurationVersion = configuration.version;
        if (!prof->WaitForNextThreadSamplingCycle(configuration))
        {
            return;
        }
        // Timeout completion admits one cohort under this private snapshot.
        // Later configuration changes apply at the next cohort boundary.
        if (configuration.version != previousConfigurationVersion)
        {
            iteration = 0;
        }

        if (ShouldTrackIterations(configuration))
        {
            iteration++;
        }
        else
        {
            iteration = 0;
        }

        const auto samplingType = GetNextSamplingType(configuration, iteration);

        if (samplingType == SamplingType::Continuous && ShouldTrackIterations(configuration))
        {
            iteration = 0;
        }

        CaptureSamples(prof, info7, samplingType, threadStacksBuffer, configuration);

        if (shutdownToken.IsCancellationRequested())
        {
            return;
        }

        threadStacksBuffer.Reset();
    }
}

void ContinuousProfiler::SamplingThreadMain(ContinuousProfiler*   prof,
                                            ShutdownToken         shutdownToken,
                                            std::promise<HRESULT> initializationResult) noexcept
{
    bool initializationResultPublished = false;
    try
    {
        SamplingThreadMainCore(prof, shutdownToken, initializationResult, initializationResultPublished);
    }
    catch (const std::exception& e)
    {
        if (!initializationResultPublished)
        {
            try
            {
                initializationResult.set_value(E_FAIL);
            }
            catch (...)
            {
            }
        }
        else
        {
            prof->MarkThreadSamplingWorkerFailed();
        }

        try
        {
            trace::Logger::Error("ContinuousProfiler sampling worker exited after an unexpected exception: ", e.what());
        }
        catch (...)
        {
        }
    }
    catch (...)
    {
        if (!initializationResultPublished)
        {
            try
            {
                initializationResult.set_value(E_FAIL);
            }
            catch (...)
            {
            }
        }
        else
        {
            prof->MarkThreadSamplingWorkerFailed();
        }

        try
        {
            trace::Logger::Error("ContinuousProfiler sampling worker exited after an unknown exception.");
        }
        catch (...)
        {
        }
    }
}

void ContinuousProfiler::SetGlobalInfo7(ICorProfilerInfo7* cor_profiler_info7)
{
    info7               = cor_profiler_info7;
    this->helper.info7_ = cor_profiler_info7;
    profiler_info.store(cor_profiler_info7, std::memory_order_release);
}

void ContinuousProfiler::SetGlobalInfo12(ICorProfilerInfo12* cor_profiler_info12)
{
    // ICorProfilerInfo12 derives from ICorProfilerInfo7, so we can use it as ICorProfilerInfo7
    SetGlobalInfo7(cor_profiler_info12);
}

void ContinuousProfiler::SetStackWalker(IStackWalker* walker)
{
    stackWalker_        = walker;
    helper.stackWalker_ = walker;
}

IStackWalker* ContinuousProfiler::GetStackWalker() const
{
    return stackWalker_;
}

void ContinuousProfiler::PrepareSelectiveSamplingBuffers()
{
    {
        std::lock_guard<std::mutex> guard(selective_sampling_buffer_lock);
        selective_sampling_buffer.reserve(kSamplesBufferDefaultSize);
    }
    {
        std::lock_guard<std::mutex> guard(selective_sampling_lock);
        selective_sampling_thread_buffer.reserve(kSelectiveSamplingMaxTraces);
    }
}

void ContinuousProfiler::StageThreadSamplingConfiguration(const unsigned int cpuSamplingIntervalMilliseconds,
                                                          const unsigned int selectiveSamplingIntervalMilliseconds)
{
    {
        std::lock_guard<std::mutex> lock(thread_sampling_configuration_mutex_);
        desired_thread_sampling_configuration_.cpuSamplingIntervalMilliseconds = cpuSamplingIntervalMilliseconds;
        desired_thread_sampling_configuration_.selectiveSamplingIntervalMilliseconds =
            selectiveSamplingIntervalMilliseconds;
        desired_thread_sampling_configuration_.version++;
    }
    thread_sampling_configuration_cv_.notify_one();
}

ThreadSamplingConfiguration ContinuousProfiler::PullThreadSamplingConfiguration() const
{
    std::lock_guard<std::mutex> lock(thread_sampling_configuration_mutex_);
    return desired_thread_sampling_configuration_;
}

bool ContinuousProfiler::WaitForNextThreadSamplingCycle(ThreadSamplingConfiguration& configuration)
{
    std::unique_lock<std::mutex> lock(thread_sampling_configuration_mutex_);
    const auto                   shouldWake = [this, &configuration]
    { return IsShutdownRequested() || configuration.version != desired_thread_sampling_configuration_.version; };

    while (!IsShutdownRequested())
    {
        if (configuration.version != desired_thread_sampling_configuration_.version)
        {
            const bool selectiveSamplingWasEnabled = configuration.SelectiveEnabled();
            configuration                          = desired_thread_sampling_configuration_;
            if (!selectiveSamplingWasEnabled && configuration.SelectiveEnabled())
            {
                nextOutdatedEntriesScan_ = std::chrono::steady_clock::now();
            }
        }

        if (!configuration.IsEnabled())
        {
            thread_sampling_configuration_cv_.wait(lock, shouldWake);
            continue;
        }

        // IsEnabled() guarantees that the selected scheduling interval is nonzero.
        const auto samplingInterval = configuration.SchedulingIntervalMilliseconds();
        const bool interrupted =
            thread_sampling_configuration_cv_.wait_for(lock, std::chrono::milliseconds(samplingInterval), shouldWake);
        if (!interrupted)
        {
            return true;
        }
    }

    return false;
}

bool ContinuousProfiler::StartThreadSampling() noexcept
{
    if (IsShutdownRequested() || HasThreadSamplingWorkerFailed())
    {
        return false;
    }

    if (thread_sampling_thread_ != nullptr)
    {
        return true;
    }

    try
    {
        // Apply must not report activation until the CLR has accepted this native worker. Start the thread in the
        // quiescent state, wait for InitializeCurrentThread, and publish configuration only after this handshake
        // succeeds. A failed handshake leaves no running worker. Bootstrap failure is terminal for the service;
        // incremental failure preserves committed producer branches and allows a later Apply to retry this worker.
        std::promise<HRESULT> initializationResult;
        auto                  initialized = initializationResult.get_future();
        thread_sampling_thread_           = std::make_unique<std::thread>(SamplingThreadMain, this, GetShutdownToken(),
                                                                          std::move(initializationResult));

        const auto result = initialized.get();
        if (FAILED(result))
        {
            thread_sampling_thread_->join();
            thread_sampling_thread_.reset();
            trace::Logger::Warn("ContinuousProfiler: InitializeCurrentThread failed for the sampling worker. HRESULT=",
                                trace::HResultStr(result));
            return false;
        }
        return true;
    }
    catch (...)
    {
        if (thread_sampling_thread_ != nullptr && thread_sampling_thread_->joinable())
        {
            thread_sampling_thread_->join();
        }
        thread_sampling_thread_.reset();
        return false;
    }
}

bool ContinuousProfiler::HasThreadSamplingWorkerFailed() const noexcept
{
    return thread_sampling_worker_failed_.load(std::memory_order_acquire);
}

void ContinuousProfiler::MarkThreadSamplingWorkerFailed() noexcept
{
    thread_sampling_worker_failed_.store(true, std::memory_order_release);
}

void ContinuousProfiler::Shutdown()
{
    {
        std::unique_lock<std::mutex> lock(thread_sampling_configuration_mutex_);
        if (shutdown_requested_.load(std::memory_order_acquire))
        {
            // Shutdown is terminal, but the caller that loses the admission race must still wait for the owner to
            // finish teardown. Returning here would allow CorProfiler::Shutdown to return while the owner is still
            // using CLR APIs.
            thread_sampling_configuration_cv_.wait(lock, [this] { return shutdown_completed_; });
            return;
        }

        // Admission closure and shutdown cancellation are separate DAG nodes. Close the gate first so every operation
        // that can subsequently observe shutdown was either admitted before the terminal boundary or rejected by it.
        continuous_profiler::CloseShutdownAdmissions();
        shutdown_requested_.store(true, std::memory_order_release);
    }

    // Shutdown wait-for DAG:
    //
    //   Shutdown -> SetNativeContext -> thread_span_context_lock -> sampling worker -> StackWalkGuard
    //
    // The sampling worker holds thread_span_context_lock while it captures stacks. Therefore every cancellation
    // signal that can release the sampling worker must be issued before Shutdown waits for SetNativeContext. Otherwise
    // the callback drain creates a deferred-release cycle back to this Shutdown call.
    //
    // Lock waits release their associated mutex while sleeping; joins wait for the owned thread to terminate. The
    // required ordering is close admission, signal producers, drain EventPipe, join the sampling worker, drain managed
    // callbacks, then join the StackWalkGuard dependency.

    // An operation that crossed the CAS gate before closure remains counted and is drained below. A later operation
    // cannot enter even if it observes the old pointer or an old producer configuration.
    profiler_info.store(nullptr, std::memory_order_release);

    // Phase 1 (non-blocking): with admission closed, broadcast terminal cancellation to every producer branch. The
    // shutdown predicate was transitioned while holding thread_sampling_configuration_mutex_, so a disabled sampling
    // worker cannot miss this notification between testing the predicate and registering its unbounded CV wait. The
    // shared shutdown token makes in-flight allocation and periodic DSS frame callbacks return S_FALSE.
    UpdateAllocationSamplingTarget(0);
    if (stackWalker_ != nullptr)
    {
        // If the sampler is waiting for a guard probe, this wakes the await first so its suspension guard can resume
        // the target. Resuming the target may in turn release the probe worker. This request neither joins nor
        // destroys the walker.
        stackWalker_->RequestShutdown();
    }
    thread_sampling_configuration_cv_.notify_all();

    // Phase 2 (blocking, no lifecycle/configuration locks held): drain the independent allocation branch before
    // joining the periodic-sampling dependency chain.
    StopAllocationSamplingSession();

    if (thread_sampling_thread_ != nullptr && thread_sampling_thread_->joinable())
    {
#if defined(_WIN32)
        // Wait for the sampler to exit without calling the CloseHandle hook
        // in std::thread::join. Defer that handle cleanup until the probe drains.
        if (::WaitForSingleObject(thread_sampling_thread_->native_handle(), INFINITE) != WAIT_OBJECT_0)
        {
            thread_sampling_thread_->join();
        }
#else
        thread_sampling_thread_->join();
        thread_sampling_thread_.reset();
        trace::Logger::Info("ContinuousProfiler sampling thread stopped.");
#endif
    }

    // The sampling worker has now released thread_span_context_lock, so an admitted SetNativeContext callback can no
    // longer be held behind the worker's stack-capture dependency chain. Drain those callbacks before allowing the
    // profiler shutdown callback to return; this is the lifetime fence for the borrowed ICorProfilerInfo pointer.
    continuous_profiler::WaitForShutdownAdmissions();

    // Drain workers that can still enter CLR before releasing profiler state.
    const bool canCloseSamplerHandle = stackWalker_ == nullptr || stackWalker_->WaitForShutdown();

#if defined(_WIN32)
    if (thread_sampling_thread_ != nullptr)
    {
        if (!canCloseSamplerHandle && thread_sampling_thread_->joinable())
        {
            // Closing the finished sampler's handle could still enter a
            // blocked hook. Retain the handle until process exit.
            (void)thread_sampling_thread_.release();
        }
        else
        {
            if (thread_sampling_thread_->joinable())
                thread_sampling_thread_->join();
            thread_sampling_thread_.reset();
            trace::Logger::Info("ContinuousProfiler sampling thread stopped.");
        }
    }
#else
    (void)canCloseSamplerHandle;
#endif

    {
        std::lock_guard<std::mutex> lock(thread_sampling_configuration_mutex_);
        shutdown_completed_ = true;
    }
    thread_sampling_configuration_cv_.notify_all();
}

bool ContinuousProfiler::IsShutdownRequested() const noexcept
{
    return GetShutdownToken().IsCancellationRequested();
}

ShutdownToken ContinuousProfiler::GetShutdownToken() const noexcept
{
    return ShutdownToken(shutdown_requested_);
}

static thread_span_context GetCurrentSpanContext(ThreadID tid)
{
    std::lock_guard<std::mutex> guard(thread_span_context_lock);
    return GetContext(tid);
}

ThreadState* ContinuousProfiler::GetCurrentThreadState(ThreadID tid)
{
    std::lock_guard<std::mutex> guard(thread_state_lock_);
    return managed_tid_to_state_[tid];
}

// You can read about the ETW event format for AllocationTick at
// https://docs.microsoft.com/dotnet/framework/performance/garbage-collection-etw-events#gcallocationtick_v3-event
// or, if that is not working, a search for "GCAllocationTick ETW" will get you there.
// As of this comment, the above link only documents v3 of the event, with v4 undocumented but
// by source traversal differs only by the addition of the actual size of the just-allocated object
// Do not be fooled by "AllocationAmount" which is set to the 100kb sampling limit.

// https://github.com/dotnet/runtime/blob/cdb6e1d5f9075214c8a58ca75d5314b5dc64daed/src/coreclr/vm/ClrEtwAll.man#L1157

// AllocationAmount     int32
// AllocationKind       int32
// InstanceId           int16
// AllocationAmount64   int64
// TypeId               pointer
// TypeName             ucs2 string, null terminated, variable length
// HeapIndex            int32
// Address              pointer
// AllocatedSize        int64

constexpr auto EtwPointerSize                         = sizeof(void*);
constexpr auto AllocationTickV4TypeNameStartByteIndex = 4 + 4 + 2 + 8 + EtwPointerSize;
constexpr auto AllocationTickV4SizeWithoutTypeName    = 4 + 4 + 2 + 8 + EtwPointerSize + 4 + EtwPointerSize + 8;

bool FinalizeAllocationStackCapture(const ShutdownToken&             shutdownToken,
                                    const HRESULT                    captureResult,
                                    std::vector<FunctionIdentifier>& threadStack)
{
    // CoreCLR translates any non-S_OK frame callback result into
    // CORPROF_E_STACKSNAPSHOT_ABORTED when DoStackSnapshot returns.
    if (captureResult == S_FALSE || captureResult == CORPROF_E_STACKSNAPSHOT_ABORTED ||
        shutdownToken.IsCancellationRequested())
    {
        threadStack.clear();
        return false;
    }

    if (FAILED(captureResult))
    {
        trace::Logger::Debug("DoStackSnapshot failed. HRESULT=0x", std::setfill('0'), std::setw(8), std::hex,
                             captureResult);
    }

    return true;
}

bool CaptureAllocationStack(ContinuousProfiler*              prof,
                            const ShutdownToken&             shutdownToken,
                            std::vector<FunctionIdentifier>& threadStack)
{
    DoStackSnapshotParams doStackSnapshotParams(prof, &threadStack, shutdownToken);
    const HRESULT         hr = prof->info7->DoStackSnapshot((ThreadID)NULL, &HandleStackFrame, COR_PRF_SNAPSHOT_DEFAULT,
                                                            &doStackSnapshotParams, nullptr, 0);
    return FinalizeAllocationStackCapture(shutdownToken, hr, threadStack);
}

AllocationSubSampler::AllocationSubSampler(uint32_t targetPerCycle_, uint32_t secondsPerCycle_)
    : targetPerCycle(targetPerCycle_)
    , secondsPerCycle(secondsPerCycle_)
    , seenThisCycle(0)
    , sampledThisCycle(0)
    , seenLastCycle(0)
    , startupCyclesRemaining(kStartupAllocationPacedCycles)
    , startupNextSampleAllowedAt(std::chrono::steady_clock::now())
    , nextCycleStartMillis(
          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()))
    , sampleLock()
    , rand(std::default_random_engine((unsigned int)(nextCycleStartMillis.count())))
{
}

void AllocationSubSampler::SetTargetPerCycle(const uint32_t target) noexcept
{
    std::lock_guard<std::mutex> guard(sampleLock);
    if (targetPerCycle.load(std::memory_order_relaxed) == target)
    {
        return;
    }

    // A changed nonzero target begins a new pacing epoch. Reset the state while callbacks are excluded, then publish
    // the target last so a callback that observes it also observes the matching pacing state through sampleLock.
    if (target != 0)
    {
        seenThisCycle              = 0;
        sampledThisCycle           = 0;
        seenLastCycle              = 0;
        startupCyclesRemaining     = kStartupAllocationPacedCycles;
        startupNextSampleAllowedAt = std::chrono::steady_clock::now();
        nextCycleStartMillis =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()) +
            std::chrono::seconds(secondsPerCycle);
    }
    targetPerCycle.store(target, std::memory_order_relaxed);
}

uint32_t AllocationSubSampler::TargetPerCycle() const noexcept
{
    return targetPerCycle.load(std::memory_order_relaxed);
}

void AllocationSubSampler::AdvanceCycle(std::chrono::milliseconds now)
{
    nextCycleStartMillis = now + std::chrono::seconds(secondsPerCycle);
    seenLastCycle        = seenThisCycle;
    seenThisCycle        = 0;
    sampledThisCycle     = 0;
    if (startupCyclesRemaining > 0)
    {
        --startupCyclesRemaining;
    }
}

// We want to sample T items out of N per unit time, where N is unknown and may be < T or may be orders
// of magnitude bigger than T.  One excellent approach for this is reservoir sampling, where new items
// displace existing samples such that the end result is a uniform sample of N.  However, our overhead is not
// just limited to the subscription to the AllocationTick events, but also the additional
// captured data (e.g., the stack trace, locking and copying the span context).  Therefore, reservoir "replacements"
// where an already-captured item gets displaced by a new one add additional undesired overhead.  How much?
// Well, some monte carlo experiments with (e.g.) T=100 and N=1000 suggest that the wasted overhead on unsent data
// would be Waste~=230, a tremendous waste of CPU cycles to collect and then discard 230 stack traces, etc.
// Instead, let's treat the current cycle as statistically very similar to the last one, and sample 1/X events
// where X is based on what N was last time.  Not the most elegant approach, but simple to code and errs on the
// side of reduced/capped overhead.
bool AllocationSubSampler::ShouldSample()
{
    std::lock_guard<std::mutex> guard(sampleLock);
    const auto                  currentTargetPerCycle = targetPerCycle.load(std::memory_order_relaxed);

    if (currentTargetPerCycle == 0)
    {
        return false;
    }

    auto now =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
    auto steadyNow = std::chrono::steady_clock::now();

    if (now > nextCycleStartMillis)
    {
        AdvanceCycle(now);
    }
    seenThisCycle++;
    if (sampledThisCycle >= currentTargetPerCycle)
    {
        return false;
    }

    // During the first startup cycles, avoid a burst where the first targetPerCycle allocations
    // are sampled almost immediately. Keeping minimum spacing between accepted samples prevents early
    // buffer pressure while preserving the target upper bound for the cycle.
    if (startupCyclesRemaining > 0 && steadyNow < startupNextSampleAllowedAt)
    {
        return false;
    }

    // roll a [1,lastCycle] die, and if it comes up <= currentTargetPerCycle, it wins
    // But lastCycle could be 0, so normalize that to 1.
    std::uniform_int_distribution<uint32_t> rando(1, std::max(seenLastCycle, (uint32_t)1));
    bool                                    sample = rando(rand) <= currentTargetPerCycle;
    if (sample)
    {
        sampledThisCycle++;
        if (startupCyclesRemaining > 0)
        {
            const auto minimumSampleSpacing =
                std::chrono::milliseconds(std::chrono::seconds(secondsPerCycle)) / currentTargetPerCycle;
            startupNextSampleAllowedAt = steadyNow + minimumSampleSpacing;
        }
    }
    return sample;
}

void ContinuousProfiler::AllocationTick(const ShutdownToken& shutdownToken, ULONG dataLen, LPCBYTE data)
{
    // The admission cap is authoritative. If EventPipe cleanup failed after
    // disablement, residual callbacks pay only this relaxed atomic read.
    auto* const allocationSampler = allocationSubSampler.get();
    if (shutdownToken.IsCancellationRequested() || allocationSampler == nullptr ||
        allocationSampler->TargetPerCycle() == 0)
    {
        return;
    }

    // try to acquire shared lock without blocking
    // and return early if attempt was unsuccessful -
    // CaptureSamples acquired exclusive lock
    // and it's not safe to proceed
    std::shared_lock<std::shared_mutex> shared_lock(profiling_lock, std::try_to_lock);
    if (!shared_lock.owns_lock())
    {
        // can't continue if suspension already started
        trace::Logger::Debug("Possible runtime suspension in progress, can't safely process allocation tick.");
        return;
    }

    // Recheck through ShouldSample() after taking the profiling lock. A disable
    // racing the fast gate must still close admission before stack capture.
    if (shutdownToken.IsCancellationRequested() || !allocationSampler->ShouldSample())
    {
        return;
    }

    // The event is a set of fixed-size fields followed by a UCS-2, null-terminated type name.
    // The type-name region must be present, hold at least the 2-byte null terminator, and be a
    // whole number of UCS-2 code units. Otherwise the character-count computation below
    // (typeNameCharLen) underflows and the type name would be read past the end of the event.
    if (dataLen < AllocationTickV4SizeWithoutTypeName + sizeof(WCHAR) ||
        (dataLen - AllocationTickV4SizeWithoutTypeName) % sizeof(WCHAR) != 0)
    {
        trace::Logger::Debug("AllocationTick: event payload too small or malformed (", dataLen, " bytes), ignoring.");
        return;
    }

    // In v4 it's the last field, so use a relative offset from the end
    uint64_t allocatedSize = *((uint64_t*)&(data[dataLen - 8]));
    // Here's the first byte of the typeName
    WCHAR* typeName = (WCHAR*)&data[AllocationTickV4TypeNameStartByteIndex];

    // and its length can be derived without iterating it since there is only the one variable-length field
    // account for the null char
    size_t typeNameCharLen = (dataLen - AllocationTickV4SizeWithoutTypeName) / 2 - 1;

    ThreadID      threadId;
    const HRESULT hr = info7->GetCurrentThreadID(&threadId);
    if (FAILED(hr))
    {
        trace::Logger::Debug("GetCurrentThreadId failed, ", hr);
        return;
    }

    // TODO: not used at the moment, setting for consistency
    this->stats_ = SamplingStatistics();

    auto unknownThreadState = ThreadState();
    auto spanCtx            = GetCurrentSpanContext(threadId);
    auto threadState        = GetCurrentThreadState(threadId);
    if (threadState == nullptr)
    {
        threadState = &unknownThreadState;
    }
    // Note that by using a local buffer that we will copy as a whole into the
    // "main" one later, we gain atomicity and improved concurrency, but lose out on a shared
    // string-coding dictionary for all the allocation samples in a cycle.  The tradeoffs here
    // are non-obvious and the code+locking complexity to share codes would be high, so this will do
    // until proven otherwise.  The managed code specifically understands that the strings in each
    // allocation sample are coded separately so if this changes, that code will need to change too.
    std::vector<unsigned char> localBytes;
    ThreadSamplesBuffer        localBuf = ThreadSamplesBuffer(&localBytes);
    localBuf.AllocationSample(allocatedSize, typeName, typeNameCharLen, threadId, threadState, spanCtx);

    std::vector<FunctionIdentifier> threadStack;

    {
        std::lock_guard<std::mutex> guard(name_cache_lock);
        this->helper.ClearFunctionIdentifierCache();

        if (!CaptureAllocationStack(this, shutdownToken, threadStack))
        {
            return;
        }
        ResolveFrames(this, threadStack, localBuf);
    }

    if (shutdownToken.IsCancellationRequested())
    {
        return;
    }

    localBuf.EndSample();
    if (localBuf.IsOverflowed())
    {
        return;
    }

    continuous_profiler::ShutdownAdmission admission;
    if (!admission)
    {
        return;
    }

    // This is the allocation-sampling publication boundary, distinct from the callback-root admission that protects
    // the lifetime of GetCurrentThreadID and DoStackSnapshot. A shutdown that closes between those points discards
    // this completed sample while its outer admission keeps the callback visible to the shutdown drain.
    AllocationSamplingAppendToBuffer(static_cast<int32_t>(localBytes.size()), localBytes.data());
}

bool ContinuousProfiler::StartAllocationSamplingSession() noexcept
{
    if (allocation_sampling_session_state_ == AllocationSamplingSessionState::PermanentlyDisabled)
    {
        return false;
    }

    if (allocationSubSampler == nullptr)
    {
        try
        {
            // Construct allocation admission closed. Starting the EventPipe session publishes this stable target
            // before allocation callbacks can be delivered; the committed configuration opens admission afterward.
            allocationSubSampler = std::make_unique<AllocationSubSampler>(0, 60);
        }
        catch (...)
        {
            return false;
        }
    }

    if (allocation_sampling_session_state_ == AllocationSamplingSessionState::Active)
    {
        return true;
    }

    EVENTPIPE_SESSION candidateSession = 0;
    const HRESULT     hr = allocationSamplingSessionProvider_.StartAllocationSamplingSession(&candidateSession);
    if (FAILED(hr) || candidateSession == 0)
    {
        // A failed CLR start has no documented rollback contract for a nonzero output handle. Preserve that handle
        // only as evidence and permanently close this producer branch: it must never be retried, reused, or stopped.
        // CPU and selective sampling remain independent and may continue or activate later.
        session_                           = candidateSession;
        allocation_sampling_session_state_ = AllocationSamplingSessionState::PermanentlyDisabled;
        trace::Logger::Error("Allocation sampling is permanently disabled after EventPipe session start failed. "
                             "HRESULT=",
                             trace::HResultStr(hr));
        return false;
    }

    session_                           = candidateSession;
    allocation_sampling_session_state_ = AllocationSamplingSessionState::Active;
    trace::Logger::Info("ContinuousProfiler::MemoryProfiling started.");
    return true;
}

bool ContinuousProfiler::IsAllocationSamplingPermanentlyDisabled() const noexcept
{
    return allocation_sampling_session_state_ == AllocationSamplingSessionState::PermanentlyDisabled;
}

void ContinuousProfiler::UpdateAllocationSamplingTarget(const unsigned int maxMemorySamplesPerMinute) noexcept
{
    if (allocationSubSampler != nullptr)
    {
        allocationSubSampler->SetTargetPerCycle(maxMemorySamplesPerMinute);
    }
}

bool ContinuousProfiler::StopAllocationSamplingSession() noexcept
{
    // Make the allocation branch logically disabled before asking the CLR to stop its physical producer. Current
    // service callers already do this before committing a disabled snapshot or beginning terminal teardown; keeping
    // the invariant here prevents a future caller from leaving publication enabled after an ambiguous stop failure.
    UpdateAllocationSamplingTarget(0);

    if (allocation_sampling_session_state_ == AllocationSamplingSessionState::PermanentlyDisabled)
    {
        return false;
    }

    if (allocation_sampling_session_state_ == AllocationSamplingSessionState::None)
    {
        return true;
    }

    // A successful EventPipe stop prevents future delivery and drains an in-flight EventPipeEventDelivered callback.
    // A failed stop has an ambiguous outcome, so terminal teardown cannot rely on it as the callback lifetime fence:
    // callback-root ShutdownAdmission supplies that independent proof. Admission (and, for terminal teardown, the
    // shutdown flag) must therefore be closed before this call so a current-thread DSS can abort promptly. Never call
    // this method from EventPipeEventDelivered itself: waiting for the current callback would self-deadlock.
    const HRESULT hr = allocationSamplingSessionProvider_.StopAllocationSamplingSession(session_);
    if (FAILED(hr))
    {
        // The CLR may have stopped the session despite returning failure. Preserve the handle only as evidence of
        // the ambiguous outcome; no subsequent path may start, reuse, or stop it again.
        allocation_sampling_session_state_ = AllocationSamplingSessionState::PermanentlyDisabled;
        trace::Logger::Warn(
            "Allocation sampling admission is permanently closed because its EventPipe session stop failed; "
            "residual EventPipe overhead may remain. HRESULT=0x",
            std::setfill('0'), std::setw(8), std::hex, hr);
        return false;
    }
    session_                           = 0;
    allocation_sampling_session_state_ = AllocationSamplingSessionState::None;

    trace::Logger::Info("ContinuousProfiler allocation sampling session stopped.");
    return true;
}

void ContinuousProfiler::ThreadCreated(ThreadID thread_id)
{
    // So it seems the Thread* items can be/are called out of order.  ThreadCreated doesn't carry any valuable
    // ThreadState information so this is a deliberate nop.  The other methods will fault in ThreadStates
    // as needed.
    // Hopefully the destroyed event is not called out of order with the others... if so, the worst that happens
    // is we get an empty name string and a 0 in the native ID column
}
void ContinuousProfiler::ThreadDestroyed(ThreadID thread_id)
{
    {
        std::lock_guard<std::mutex> guard(thread_state_lock_);

        const ThreadState* state = managed_tid_to_state_[thread_id];

        delete state;

        managed_tid_to_state_.erase(thread_id);
    }
    {
        std::lock_guard<std::mutex> guard(thread_span_context_lock);

        thread_span_context_map.Remove(thread_id);
    }
}
void ContinuousProfiler::ThreadNameChanged(ThreadID thread_id, ULONG cch_name, WCHAR name[])
{
    std::lock_guard<std::mutex> guard(thread_state_lock_);

    ThreadState* state = managed_tid_to_state_[thread_id];
    if (state == nullptr)
    {
        state                            = new ThreadState();
        managed_tid_to_state_[thread_id] = state;
    }
    state->thread_name_.clear();
    state->thread_name_.append(name, cch_name);
}

template <typename TKey, typename TValue>
NameCache<TKey, TValue>::NameCache(const size_t maximum_size, const TValue default_value)
    : max_size_(maximum_size), default_value_(default_value)
{
}

template <typename TKey, typename TValue>
TValue NameCache<TKey, TValue>::Get(TKey key)
{
    const auto found = map_.find(key);
    if (found == map_.end())
    {
        return default_value_;
    }
    // This voodoo moves the single item in the iterator to the front of the list
    // (as it is now the most-recently-used)
    list_.splice(list_.begin(), list_, found->second);
    return found->second->second;
}

template <typename TKey, typename TValue>
TValue NameCache<TKey, TValue>::Put(TKey key, TValue val)
{
    const auto pair = std::pair(key, val);
    list_.push_front(pair);
    map_[key] = list_.begin();

    if (map_.size() > max_size_)
    {
        const auto& lru       = list_.back();
        const auto  old_value = lru.second;
        map_.erase(lru.first);
        list_.pop_back();
        return old_value;
    }
    return default_value_;
}

template <typename TKey, typename TValue>
void NameCache<TKey, TValue>::Clear()
{
    map_.clear();
    list_.clear();
}

} // namespace continuous_profiler

extern "C"
{
    EXPORTTHIS int32_t ContinuousProfilerReadThreadSamples(int32_t len, unsigned char* buf)
    {
        try
        {
            uint32_t samplingInterval = 0;
            return ThreadSamplingConsumeOneThreadSample(len, buf, &samplingInterval);
        }
        catch (...)
        {
            return 0;
        }
    }
    EXPORTTHIS int32_t STDAPICALLTYPE ContinuousProfilerReadThreadSamplesV2(int32_t        len,
                                                                            unsigned char* buf,
                                                                            uint32_t*      samplingInterval)
    {
        if (samplingInterval != nullptr)
        {
            *samplingInterval = 0;
        }

        try
        {
            return ThreadSamplingConsumeOneThreadSample(len, buf, samplingInterval);
        }
        catch (...)
        {
            return 0;
        }
    }
    EXPORTTHIS int32_t ContinuousProfilerReadAllocationSamples(int32_t len, unsigned char* buf)
    {
        return AllocationSamplingConsumeAndReplaceBuffer(len, buf);
    }
    EXPORTTHIS int32_t SelectiveSamplerReadThreadSamples(int32_t len, unsigned char* buf)
    {
        return SelectiveSamplingConsumeAndClearBuffer(len, buf);
    }
    EXPORTTHIS void ContinuousProfilerNotifySpanStopped(uint64_t traceIdHigh, uint64_t traceIdLow, uint64_t spanId)
    {
        std::lock_guard<std::mutex>                    guard(thread_span_context_lock);
        const continuous_profiler::thread_span_context spanContext = {traceIdHigh, traceIdLow, spanId};
        thread_span_context_map.Remove(spanContext);
    }
    EXPORTTHIS void ContinuousProfilerSetNativeContext(uint64_t traceIdHigh, uint64_t traceIdLow, uint64_t spanId)
    {
        // This method is called anytime thread-span association changes, e.g. when activity is started/stopped or
        // when suspension/resumption occurs.

        continuous_profiler::ShutdownAdmission admission;
        if (!admission)
        {
            trace::Logger::Debug("ContinuousProfilerSetNativeContext skipped: profiler callback admission is closed.");
            return;
        }

        ThreadID    threadId;
        auto* const info = profiler_info.load(std::memory_order_acquire);
        if (info == nullptr)
        {
            trace::Logger::Debug("ContinuousProfilerSetNativeContext skipped: profiler_info is null.");
            return;
        }

        const HRESULT hr = info->GetCurrentThreadID(&threadId);
        if (FAILED(hr))
        {
            trace::Logger::Debug("GetCurrentThreadID failed. HRESULT=0x", std::setfill('0'), std::setw(8), std::hex,
                                 hr);
            return;
        }
        std::lock_guard<std::mutex> guard(thread_span_context_lock);

        const continuous_profiler::thread_span_context newSpanContext = {traceIdHigh, traceIdLow, spanId};
        thread_span_context_map.Put(threadId, newSpanContext);
    }
    EXPORTTHIS void SelectiveSamplingStart(uint64_t traceIdHigh, uint64_t traceIdLow)
    {
        if (profiler_info.load(std::memory_order_acquire) == nullptr)
        {
            return;
        }

        const continuous_profiler::trace_context context = {traceIdHigh, traceIdLow};
        if (context.IsDefault())
        {
            return;
        }

        // Don't allow for too many samples at once
        if (continuous_profiler::TryAddSelectiveSamplingTrace(context, std::chrono::steady_clock::now()))
        {
            return;
        }

        trace::Logger::Warn("SelectiveSamplingStart: ignoring request to start sampling for trace {",
                            "traceIdHigh: ", traceIdHigh, ", traceIdLow: ", traceIdLow,
                            "} because maximum number of traces is already being sampled.");
    }

    EXPORTTHIS void SelectiveSamplingStop(uint64_t traceIdHigh, uint64_t traceIdLow)
    {
        if (profiler_info.load(std::memory_order_acquire) == nullptr)
        {
            return;
        }

        const continuous_profiler::trace_context context = {traceIdHigh, traceIdLow};
        if (context.IsDefault())
        {
            return;
        }
        continuous_profiler::RemoveSelectiveSamplingTrace(context);
    }
}
