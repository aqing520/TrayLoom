#include "fps.h"
#include <evntrace.h>
#include <evntcons.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <numeric>
#include <thread>

namespace trayloom {
namespace {
constexpr GUID dxgi{0xca11c036, 0x0102, 0x4a2d, {0xa6, 0xad, 0xf0, 0x3c, 0xfe, 0xd5, 0xd3, 0xc9}};
constexpr GUID sessionId{0x4e310d34, 0xc901, 0x40c6, {0x8f, 0xd2, 0xad, 0x03, 0x82, 0xa1, 0x6e, 0x96}};
constexpr USHORT present = 42, overlay = 55;
constexpr UINT testPresent = 1; // DXGI_PRESENT_TEST
using Stamp = LONGLONG;
Stamp counter() {
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

struct Properties {
    EVENT_TRACE_PROPERTIES p{};
    wchar_t name[96]{};
    Properties() {
        p.Wnode.BufferSize = sizeof(Properties);
        p.LoggerNameOffset = offsetof(Properties, name);
    }
};

struct Start {
    DWORD thread = 0;
    USHORT id = 0;
    Tick chain = 0;
    Stamp time = 0;
};
struct Chain {
    Tick id = 0;
    std::vector<Stamp> frames;
    Stamp last() const { return frames.empty() ? 0 : frames.back(); }
};
} // namespace

struct FpsMonitor::Trace {
    DWORD pid;
    Stamp frequency;
    TRACEHANDLE session = 0, reader = INVALID_PROCESSTRACE_HANDLE;
    HANDLE owner = nullptr, stop = nullptr;
    std::jthread consumer, flusher;
    std::atomic<bool> ended = false;
    // Only the ETW consumer touches pending starts. The sampler shares completed calls.
    std::array<Start, 32> starts{};
    std::mutex guard;
    std::array<Chain, 8> chains{};
    Tick selected = 0;

    explicit Trace(DWORD target) : pid(target) {
        LARGE_INTEGER hz{};
        QueryPerformanceFrequency(&hz);
        frequency = hz.QuadPart;
    }
    ~Trace() {
        if (stop)
            SetEvent(stop);
        if (flusher.joinable())
            flusher.join();
        if (session) {
            Properties config;
            ControlTraceW(session, nullptr, &config.p, EVENT_TRACE_CONTROL_STOP);
        }
        if (reader != INVALID_PROCESSTRACE_HANDLE)
            CloseTrace(reader);
        if (consumer.joinable())
            consumer.join();
        if (stop)
            CloseHandle(stop);
        if (owner)
            CloseHandle(owner);
    }

    ULONG start() {
        DWORD desktop = 0;
        if (!ProcessIdToSessionId(GetCurrentProcessId(), &desktop))
            return GetLastError();
        wchar_t name[96];
        swprintf_s(name, L"TrayLoom.FPS.%lu", desktop);
        // The local mutex handle disappears on process death, unlike an ETW session.
        owner = CreateMutexW(nullptr, FALSE, name);
        if (!owner)
            return GetLastError();
        if (GetLastError() == ERROR_ALREADY_EXISTS)
            return ERROR_ALREADY_EXISTS;
        GUID guid = sessionId;
        guid.Data1 ^= desktop;
        Properties config;
        auto& p = config.p;
        p.Wnode.Guid = guid;
        p.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
        p.Wnode.ClientContext = 1; // QPC
        p.LogFileMode = EVENT_TRACE_REAL_TIME_MODE | EVENT_TRACE_NO_PER_PROCESSOR_BUFFERING;
        p.BufferSize = 16;
        p.MinimumBuffers = 2;
        p.MaximumBuffers = 16;
        p.FlushTimer = 1;
        TRACEHANDLE created{};
        auto error = StartTraceW(&created, name, &p);
        if (error == ERROR_ALREADY_EXISTS) {
            Properties old;
            if (ControlTraceW(0, name, &old.p, EVENT_TRACE_CONTROL_QUERY) || old.p.Wnode.Guid != guid)
                return error;
            if (ControlTraceW(0, name, &old.p, EVENT_TRACE_CONTROL_STOP))
                return error;
            error = StartTraceW(&created, name, &p);
        }
        if (error)
            return error;
        session = created;
        EVENT_TRACE_LOGFILEW log{};
        log.LoggerName = name;
        log.ProcessTraceMode =
            PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD | PROCESS_TRACE_MODE_RAW_TIMESTAMP;
        log.EventRecordCallback = record;
        log.Context = this;
        reader = OpenTraceW(&log);
        if (reader == INVALID_PROCESSTRACE_HANDLE)
            return GetLastError();

        // EVENT_FILTER_EVENT_ID with four inline USHORT entries.
        struct {
            BOOLEAN include;
            UCHAR reserved;
            USHORT count, ids[4];
        } events{TRUE, 0, 4, {present, present + 1, overlay, overlay + 1}};
        EVENT_FILTER_DESCRIPTOR filters[] = {
            {reinterpret_cast<ULONGLONG>(&pid), sizeof(pid), EVENT_FILTER_TYPE_PID},
            {reinterpret_cast<ULONGLONG>(&events), sizeof(events), EVENT_FILTER_TYPE_EVENT_ID}};
        ENABLE_TRACE_PARAMETERS params{};
        params.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
        params.EnableFilterDesc = filters;
        params.FilterDescCount = ARRAYSIZE(filters);
        error =
            EnableTraceEx2(session, &dxgi, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_VERBOSE, 2, 0, 0, &params);
        if (error)
            return error;
        stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stop)
            return GetLastError();
        try {
            consumer = std::jthread([this] {
                auto handle = reader;
                ProcessTrace(&handle, 1, nullptr, nullptr);
                ended = true;
            });
            flusher = std::jthread([this] {
                while (WaitForSingleObject(stop, 250) == WAIT_TIMEOUT && !ended) {
                    Properties flush;
                    if (ControlTraceW(session, nullptr, &flush.p, EVENT_TRACE_CONTROL_FLUSH) ==
                        ERROR_WMI_INSTANCE_NOT_FOUND)
                        break;
                }
            });
        } catch (const std::system_error&) {
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        return ERROR_SUCCESS;
    }
    static void WINAPI record(EVENT_RECORD* e) {
        auto& self = *static_cast<Trace*>(e->UserContext);
        const auto& h = e->EventHeader;
        const auto id = h.EventDescriptor.Id;
        if (h.ProcessId != self.pid || h.ProviderId != dxgi || h.EventDescriptor.Version != 0 ||
            (id != present && id != present + 1 && id != overlay && id != overlay + 1))
            return;
        auto& slots = self.starts;
        auto it = std::find_if(slots.begin(), slots.end(), [&](const Start& s) { return s.thread == h.ThreadId; });
        if (id == present || id == overlay) {
            if (it == slots.end())
                it = std::min_element(slots.begin(), slots.end(),
                                      [](const Start& a, const Start& b) { return a.time < b.time; });
            *it = {};
            const size_t width = (h.Flags & EVENT_HEADER_FLAG_32_BIT_HEADER) ? 4 : 8;
            if (e->UserDataLength < width + sizeof(UINT))
                return;
            UINT flags;
            memcpy(&flags, static_cast<const BYTE*>(e->UserData) + width, sizeof flags);
            if (flags & testPresent)
                return;
            memcpy(&it->chain, e->UserData, width);
            it->thread = h.ThreadId;
            it->time = h.TimeStamp.QuadPart;
            it->id = id;
            return;
        }
        if (it == slots.end() || it->id + 1 != id)
            return;
        const Start call = *it;
        *it = {};
        if (!call.chain || e->UserDataLength < sizeof(HRESULT) || h.TimeStamp.QuadPart < call.time ||
            h.TimeStamp.QuadPart - call.time > 2 * self.frequency)
            return;
        HRESULT result;
        memcpy(&result, e->UserData, sizeof result);
        if (result != S_OK) // Includes occluded windows and failed presents.
            return;
        self.complete(call);
    }
    void complete(const Start& call) {
        std::lock_guard lock(guard);
        auto it = std::find_if(chains.begin(), chains.end(), [&](const Chain& c) { return c.id == call.chain; });
        if (it == chains.end()) {
            it = std::min_element(chains.begin(), chains.end(),
                                  [](const Chain& a, const Chain& b) { return a.last() < b.last(); });
            it->id = call.chain;
            it->frames.clear();
        }
        auto& frames = it->frames;
        if (!frames.empty() && call.time <= frames.back())
            return;
        if (!frames.empty() && call.time - frames.back() > frequency * 2)
            frames.clear();
        // Evict in batches so the event callback does not move a minute of samples per frame.
        if (!frames.empty() && call.time - frames.front() > frequency * 61)
            frames.erase(frames.begin(), std::lower_bound(frames.begin(), frames.end(), call.time - frequency * 60));
        if (frames.size() >= 120000)
            frames.erase(frames.begin(), frames.begin() + 4096);
        frames.push_back(call.time);
    }

    std::vector<Stamp> activeFrames() {
        std::lock_guard lock(guard);
        const auto now = counter();
        const Chain* best = nullptr;
        size_t score = 0;
        for (const auto& c : chains) {
            if (c.frames.size() < 2 || now - c.last() > frequency * 2)
                continue;
            const auto since = std::lower_bound(c.frames.begin(), c.frames.end(), now - frequency * 2);
            // Ignore short bursts of desktop repainting before treating a chain as live.
            if (c.frames.end() - since < 5 || c.last() - *since < frequency / 4)
                continue;
            // A challenger needs a sustained lead over the current swap chain.
            const size_t weight = c.id == selected ? 5 : 4;
            const size_t recent = size_t(c.frames.end() - since) * weight;
            if (recent > score) {
                best = &c;
                score = recent;
            }
        }
        if (!best)
            return {};
        selected = best->id;
        const auto first = std::lower_bound(best->frames.begin(), best->frames.end(), now - frequency * 60);
        return {first, best->frames.end()};
    }
    void read(FpsData& out) {
        auto frames = activeFrames();
        if (frames.size() >= 2) {
            // Measure the cadence of successful Present calls, not time blocked inside Present.
            const auto since = std::upper_bound(frames.begin(), frames.end(), frames.back() - frequency);
            const auto first = since == frames.begin() ? since : since - 1;
            out.ms = 1000. * double(frames.back() - *first) / double(frequency) / double(frames.end() - first - 1);
            out.current = 1000. / out.ms;
            out.average = double(frequency) * double(frames.size() - 1) / double(frames.back() - frames.front());
            // 1% low is the reciprocal of the mean duration of the slowest 1% of frames.
            std::adjacent_difference(frames.begin(), frames.end(), frames.begin());
            const auto firstInterval = frames.begin() + 1;
            const auto cut = firstInterval + (frames.size() - 1 + 99) / 100;
            std::nth_element(firstInterval, cut, frames.end(), std::greater<Stamp>{});
            out.low =
                double(frequency) * double(cut - firstInterval) / double(std::accumulate(firstInterval, cut, Stamp{}));
        }
    }
};

FpsMonitor::FpsMonitor() = default;
FpsMonitor::~FpsMonitor() = default;

void FpsMonitor::reset() {
    trace.reset();
    trend = {};
    trendPid = 0;
    trendChain = 0;
    retry = 0;
}

FpsData FpsMonitor::sample(DWORD pid, Tick now) {
    FpsData out;
    out.pid = pid;
    if (trace && (trace->pid != pid || trace->ended))
        trace.reset();
    if (!pid) {
        retry = 0;
        return out;
    }
    if (!trace && now >= retry) {
        auto candidate = std::make_unique<Trace>(pid);
        const ULONG status = candidate->start();
        if (status == ERROR_SUCCESS) {
            trace = std::move(candidate);
            retry = 0;
        } else {
            denied = status == ERROR_ACCESS_DENIED || status == ERROR_PRIVILEGE_NOT_HELD;
            retry = now + (denied ? 30000 : 5000);
        }
    }
    if (!trace) {
        out.denied = denied;
        return out;
    }
    trace->read(out);
    if (out.current >= 0) {
        // A temporary focus change stops ETW. Resume history only for the same game and swap chain.
        if (trendPid != pid || trendChain != trace->selected) {
            trend = {};
            trendPid = pid;
            trendChain = trace->selected;
        }
        trend.add(now, {out.current});
        trend.append(out.points, now);
    }
    return out;
}
} // namespace trayloom
