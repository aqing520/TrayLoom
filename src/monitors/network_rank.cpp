#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <evntrace.h>
#include <evntcons.h>
#include "network_rank.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace trayloom {
namespace {
// Microsoft-Windows-Kernel-Network. Only the PID and byte count are consumed.
constexpr GUID provider{0x7dd42a49, 0x5329, 0x4832, {0x8d, 0xfd, 0x43, 0xd9, 0x79, 0x15, 0x3a, 0x88}};

template <class Table> bool connections(ULONG family, NetworkRows& out) {
    DWORD size = 0;
    if (GetExtendedTcpTable(nullptr, &size, FALSE, family, TCP_TABLE_OWNER_PID_CONNECTIONS, 0) !=
        ERROR_INSUFFICIENT_BUFFER)
        return false;
    std::vector<BYTE> data;
    for (int attempt = 0; attempt < 3 && size <= 16 * 1024 * 1024; ++attempt) {
        data.resize(size + 4096);
        size = DWORD(data.size());
        auto error = GetExtendedTcpTable(data.data(), &size, FALSE, family, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
        if (error == ERROR_INSUFFICIENT_BUFFER)
            continue;
        if (error)
            return false;
        auto table = reinterpret_cast<const Table*>(data.data());
        for (DWORD i = 0; i < table->dwNumEntries; ++i) {
            auto& row = table->table[i];
            if (row.dwState == MIB_TCP_STATE_ESTAB && row.dwOwningPid)
                out.values.try_emplace(row.dwOwningPid, Reading{0, 0}).first->second.value++;
        }
        return true;
    }
    return false;
}
} // namespace

struct NetworkRanking::Trace {
    struct Properties {
        EVENT_TRACE_PROPERTIES props{};
        wchar_t name[96]{};
    } config;
    TRACEHANDLE session = 0, reader = INVALID_PROCESSTRACE_HANDLE;
    std::jthread thread;
    std::mutex guard;
    std::unordered_map<DWORD, Traffic> pending;
    std::atomic<bool> ended = false;
    static void WINAPI record(EVENT_RECORD* e) {
        const auto& header = e->EventHeader;
        if (header.ProviderId != provider || header.EventDescriptor.Version != 0 || e->UserDataLength < 8)
            return;
        DWORD pair[2];
        memcpy(pair, e->UserData, sizeof(pair));
        Traffic delta;
        if (!pair[0] || !pair[1] || !delta.add(header.EventDescriptor.Id, pair[1]))
            return;
        auto& self = *static_cast<Trace*>(e->UserContext);
        std::lock_guard lock(self.guard);
        auto& traffic = self.pending[pair[0]];
        traffic.received += delta.received;
        traffic.sent += delta.sent;
    }
    bool start() {
        auto& p = config.props;
        p.Wnode.BufferSize = sizeof(config);
        p.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
        p.Wnode.ClientContext = 1;
        p.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
        p.LoggerNameOffset = offsetof(Properties, name);
        p.FlushTimer = 1;
        p.BufferSize = 16;
        p.MinimumBuffers = 2;
        p.MaximumBuffers = 64;
        wchar_t name[96];
        swprintf_s(name, L"TrayLoom.Network.%lu", GetCurrentProcessId());
        TRACEHANDLE created{};
        if (StartTraceW(&created, name, &p) != ERROR_SUCCESS)
            return false;
        session = created;
        EVENT_TRACE_LOGFILEW log{};
        log.LoggerName = name;
        log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
        log.EventRecordCallback = record;
        log.Context = this;
        reader = OpenTraceW(&log);
        if (reader == INVALID_PROCESSTRACE_HANDLE ||
            EnableTraceEx2(session, &provider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_VERBOSE, 0x30, 0, 0,
                           nullptr))
            return false;
        try {
            thread = std::jthread([this] {
                auto handle = reader;
                ProcessTrace(&handle, 1, nullptr, nullptr);
                ended = true;
            });
        } catch (const std::system_error&) {
            return false;
        }
        return true;
    }
    ~Trace() {
        if (session)
            ControlTraceW(session, nullptr, &config.props, EVENT_TRACE_CONTROL_STOP);
        if (reader != INVALID_PROCESSTRACE_HANDLE)
            CloseTrace(reader);
        if (thread.joinable())
            thread.join();
    }
};

NetworkRanking::NetworkRanking() = default;
NetworkRanking::~NetworkRanking() = default;
void NetworkRanking::clear() {
    trace.reset();
    last = 0;
    tried = false;
}
NetworkRows NetworkRanking::sample(Tick now) {
    NetworkRows result;
    if (!tried) {
        tried = true;
        auto candidate = std::make_unique<Trace>();
        if (candidate->start())
            trace = std::move(candidate);
    }
    if (trace && trace->ended)
        trace.reset();
    if (trace) {
        result.mode = NetworkRank::Rates;
        std::unordered_map<DWORD, Traffic> batch;
        {
            std::lock_guard lock(trace->guard);
            batch.swap(trace->pending);
        }
        if (last && now > last) {
            for (auto& [pid, t] : batch)
                result.values.emplace(pid, t.rateOver(now - last));
        }
        last = now;
    } else {
        // Standard users normally cannot start a system-wide ETW session.
        bool v4 = connections<MIB_TCPTABLE_OWNER_PID>(AF_INET, result);
        bool v6 = connections<MIB_TCP6TABLE_OWNER_PID>(AF_INET6, result);
        if (v4 || v6)
            result.mode = NetworkRank::Connections;
    }
    return result;
}
} // namespace trayloom
