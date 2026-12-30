#pragma once
#include <trayloom/model.h>
#include <winternl.h>
#include "network_rank.h"
#include <unordered_map>

namespace trayloom {
class Ranking {
    struct Times {
        LONGLONG start, user, kernel;
        Tick read, write;
    };
    std::unordered_map<DWORD, Times> prev;
    NetworkRanking network;
    Tick last = 0;
    ULONG capacity = 1024 * 1024;

  public:
    void clear() {
        network.clear();
        prev.clear();
        last = 0;
    }
    void sample(Snapshot& s, const Prefs& p, Module page, Tick now,
                const std::vector<std::pair<DWORD, double>>& counters) {
        s.ranking = page;
        s.top.clear();
        NetworkRows traffic;
        if (page == Net) {
            traffic = network.sample(now);
            s.networkRank = traffic.mode;
            if (traffic.values.empty())
                return;
        }
        if (page == RAM)
            s.compressed = missing;
        std::unordered_map<DWORD, double> byPid;
        for (auto [pid, value] : counters)
            byPid[pid] = value;
        if ((page == GPU) && byPid.empty())
            return;
        std::vector<BYTE> buf;
        ULONG bytes = 0;
        for (int i = 0; i < 4; ++i) {
            if (capacity > 128 * 1024 * 1024)
                return;
            buf.resize(capacity);
            auto status = NtQuerySystemInformation(SystemProcessInformation, buf.data(), capacity, &bytes);
            if (!status)
                break;
            if (status != LONG(0xc0000004) || i == 3)
                return;
            capacity = bytes + 256 * 1024;
        }
        if (bytes > buf.size())
            return;
        std::unordered_map<DWORD, Times> current;
        std::unordered_map<wstring, size_t> groups;
        using Info = SYSTEM_PROCESS_INFORMATION;
        // x64 Reserved1 ends with CreateTime/UserTime/KernelTime; Reserved7 contains IO_COUNTERS.
        static_assert(offsetof(Info, ImageName) == 56 && offsetof(Info, Reserved7) == 208 &&
                      offsetof(Times, read) == 24);
        for (size_t pos = 0; pos + sizeof(Info) <= bytes;) {
            auto info = reinterpret_cast<const Info*>(buf.data() + pos);
            DWORD pid = HandleToULong(info->UniqueProcessId);
            auto& name = info->ImageName;
            auto offset = uintptr_t(name.Buffer) - uintptr_t(buf.data());
            if (pid && name.Length && offset < bytes && name.Length <= bytes - offset) {
                double value = missing, upload = 0;
                if (page == RAM)
                    value = double(info->WorkingSetSize);
                else if (page == Net) {
                    if (auto it = traffic.values.find(pid); it != traffic.values.end()) {
                        value = it->second.value;
                        upload = it->second.other;
                    }
                } else if (page == GPU) {
                    if (auto it = byPid.find(pid); it != byPid.end())
                        value = it->second;
                } else {
                    auto& t = current[pid];
                    memcpy(&t, buf.data() + pos + 32, 24);
                    t.read = info->Reserved7[3].QuadPart;
                    t.write = info->Reserved7[4].QuadPart;
                    auto old = prev.find(pid);
                    if (now > last && old != prev.end() && old->second.start == t.start) {
                        const auto& a = old->second;
                        if (page == CPU)
                            value = std::min(100.,
                                             (t.kernel - a.kernel + t.user - a.user) /
                                                 ((now - last) * 100. * GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
                        if (page == Disk && t.read >= a.read && t.write >= a.write)
                            value = ((t.read - a.read) + (t.write - a.write)) * 1000. / (now - last);
                    }
                }
                if (value >= 0) {
                    wstring label(name.Buffer, name.Length / sizeof(wchar_t));
                    if (label.ends_with(L".exe"))
                        label.resize(label.size() - 4);
                    if (page == RAM && label == L"Memory Compression")
                        s.compressed = value;
                    if (p.merge) {
                        auto [it, inserted] = groups.try_emplace(label, s.top.size());
                        if (!inserted) {
                            auto& item = s.top[it->second];
                            item.value += value;
                            item.upload += upload;
                            ++item.instances;
                        } else
                            s.top.push_back({label, value, pid, 1, upload});
                    } else
                        s.top.push_back({label, value, pid, 1, upload});
                }
            }
            if (info->NextEntryOffset < sizeof(Info))
                break;
            pos += info->NextEntryOffset;
        }
        prev = std::move(current);
        last = now;
        auto count = std::min(size_t(p.rows), s.top.size());
        std::partial_sort(s.top.begin(), s.top.begin() + count, s.top.end(), [](auto& a, auto& b) {
            double x = a.value + a.upload, y = b.value + b.upload;
            return x == y ? a.pid < b.pid : x > y;
        });
        s.top.resize(count);
    }
};
} // namespace trayloom
