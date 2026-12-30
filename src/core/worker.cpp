#include "worker.h"
#include "archive.h"
#include "monitors/devices.h"
#include "monitors/engines.h"
#include "monitors/gpu.h"
#include "monitors/hardware.h"
#include "monitors/network.h"
#include "monitors/ranking.h"
#include "monitors/topology.h"
#include <powrprof.h>
#include <psapi.h>
#include <utility>
#include <objbase.h>

namespace trayloom {
namespace {
struct Sampler {
    GpuHost gpu;
    Engines engines;
    DiskProbe disk;
    NetworkProbe network;
    Ranking ranking;
    using Core = SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION;
    std::vector<Core> prev;
    std::array<Timeline, Count> history;
    Timeline vram, ping;
    Archive archive;
    std::array<Timeline*, Count + 2> streams{
        &history[CPU],     &history[GPU],     &history[RAM],       &history[Net], &history[Disk],
        &history[Battery], &history[Sensors], &history[Bluetooth], &vram,         &ping};
    ~Sampler() {
        if (prior.prefs.archive)
            archive.update(true, GetTickCount64(), streams, true);
    }
    std::array<Tick, Count> due{};
    Tick nextRank = 0, lastPing = 0, nextPack = 0;
    Request prior;
    Snapshot s;
    void processor(bool detail, bool cores) {
        const auto count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        std::vector<Core> current(count);
        ULONG bytes = 0;
        if (!NtQuerySystemInformation(SystemProcessorPerformanceInformation, current.data(),
                                      ULONG(count * sizeof(Core)), &bytes) &&
            bytes) {
            current.resize(bytes / sizeof(Core));
            LONGLONG all = 0, idle = 0, system = 0;
            if (detail && cores && prev.size() == current.size())
                s.cores.assign(current.size(), missing);
            if (prev.size() == current.size())
                for (size_t i = 0; i < current.size(); i++) {
                    auto di = current[i].IdleTime.QuadPart - prev[i].IdleTime.QuadPart;
                    auto dk = current[i].KernelTime.QuadPart - prev[i].KernelTime.QuadPart;
                    auto dt = dk + current[i].UserTime.QuadPart - prev[i].UserTime.QuadPart;
                    if (dt > 0 && di >= 0 && dk >= di && dt >= dk) {
                        all += dt;
                        idle += di;
                        system += dk - di;
                        if (detail && cores)
                            s.cores[i] = 100. * (dt - di) / dt;
                    }
                }
            if (all) {
                s.metrics[CPU].value = 100. * (all - idle) / all;
                s.kernel = 100. * system / all;
            }
            prev = std::move(current);
        } else
            prev.clear();
        if (!detail)
            return;
        if (s.topology.logical.size() != count)
            s.topology = cpuTopology(count);
        wchar_t name[256]{};
        DWORD size = sizeof(name);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                         L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, name, &size) == ERROR_SUCCESS)
            s.cpuName = name;
        struct Frequency {
            ULONG number, max, current, limit, idleMax, idle;
        };
        std::vector<Frequency> power(count);
        if (!CallNtPowerInformation(ProcessorInformation, nullptr, 0, power.data(), ULONG(count * sizeof(Frequency)))) {
            double sum = 0;
            for (auto p : power)
                sum += p.current;
            if (sum > 0)
                s.ghz = sum / count / 1000.;
        }
    }

    void battery(bool expanded, Tick now) {
        s.power = {};
        s.power.BatteryFlag = s.power.ACLineStatus = 255;
        s.power.BatteryLifeTime = DWORD(-1);
        if (!GetSystemPowerStatus(&s.power) || s.power.BatteryFlag == 128 || s.power.BatteryLifePercent > 100) {
            s.pack = {};
            nextPack = 0;
            return;
        }
        s.metrics[Battery].value = s.power.BatteryLifePercent;
        if (expanded && now >= nextPack) {
            s.pack = readPack();
            nextPack = now + 3000;
        }
    }
    void memory(bool detail) {
        PERFORMANCE_INFORMATION p{};
        s.ram = s.ramTotal = s.committed = s.commitLimit = s.cache = s.paged = s.nonpaged = missing;
        if (GetPerformanceInfo(&p, sizeof p) && p.PhysicalTotal) {
            double page = double(p.PageSize);
            s.ramTotal = p.PhysicalTotal * page;
            s.ram = (p.PhysicalTotal - p.PhysicalAvailable) * page;
            s.metrics[RAM].value = s.ram * 100. / s.ramTotal;
            s.committed = p.CommitTotal * page;
            s.commitLimit = p.CommitLimit * page;
            s.cache = p.SystemCache * page;
            s.paged = p.KernelPaged * page;
            s.nonpaged = p.KernelNonpaged * page;
        }
        if (detail)
            memoryDetails(s);
    }
    void graphics(const Request& r, Tick now, bool temp) {
        s.gpuTemp = s.vram = s.vramTotal = s.watts = s.mhz = s.gpuFan = missing;
        s.gpuName.clear();
        bool detail = r.page == GPU || r.page == Sensors;
        bool native = engines.read(s, temp, r.prefs.graphics, detail);
        if (engines.useNvml() && (!native || detail || (temp && s.gpuTemp < 0))) {
            auto engine = s.metrics[GPU];
            gpu.read(s, temp && s.gpuTemp < 0, detail, engines);
            if (native)
                s.metrics[GPU] = engine;
        } else if (r.page != GPU || !r.prefs.rows)
            gpu.release();
        vram.add(now, {s.vram});
    }
    void clearSeries(int i) {
        history[i] = {};
        s.history[i] = {};
        due[i] = 0;
        if (i == GPU) {
            vram = {};
            engines.release();
            gpu.release();
        }
        if (i == Net) {
            ping = {};
            lastPing = 0;
        }
    }
    void applyChanges(const Request& r, bool changedGPU, bool changedNet) {
        const auto& p = r.prefs;
        if (changedGPU) {
            clearSeries(GPU);
            s.gpuName.clear();
            s.gpuIndex = 0;
            s.engineLoad.fill(missing);
            s.metrics[GPU] = {};
            s.gpuTemp = s.gpuFan = s.vram = s.vramTotal = s.mhz = s.watts = missing;
        }
        s.graphics = p.graphics;
        s.adapter = p.adapter;
        s.volume = p.volume;
        if (changedNet) {
            clearSeries(Net);
            s.net = {};
            s.metrics[Net] = {};
        }
        if (p.volume != prior.prefs.volume) {
            clearSeries(Disk);
            s.disk = {};
            s.metrics[Disk] = {};
        }
        if (p.probe != prior.prefs.probe) {
            ping = {};
            lastPing = 0;
            s.net.latency = s.net.jitter = missing;
            s.net.probeTime = 0;
            s.net.status = {};
        }
        if (p.publicIp != prior.prefs.publicIp) {
            s.net.publicIp.clear();
            s.net.country.clear();
            s.net.publicExpires = 0;
            s.net.publicStatus = {};
        }
        if (r.paused != prior.paused) {
            prev.clear();
            network.close();
            disk.close();
            engines.release();
            gpu.release();
            due.fill(0);
            nextRank = 0;
            ranking.clear();
        }
        s.paused = r.paused;
    }

    void bluetooth() {
        s.devices = bluetoothDevices();
        s.connected = 0;
        auto& level = s.metrics[Bluetooth].value;
        for (const auto& d : s.devices)
            if (d.connected) {
                ++s.connected;
                if (d.battery >= 0 && d.battery <= 100 && (level < 0 || level > d.battery))
                    level = d.battery;
            }
    }

    // A completed lookup can refresh the panel without adding a rate sample.
    void refreshNetwork(const Request& r, Tick now, bool sampleRate) {
        const auto& p = r.prefs;
        if (sampleRate) {
            bool detail = r.page == Net;
            s.net = network.read(p.adapter, detail, p.alerts[Net] != 0, p.probe, p.publicIp, now);
            s.metrics[Net] = {s.net.down, s.net.up};
        } else if (!r.paused && network.pending()) {
            network.collect(s.net, now);
        }
        if (!r.paused && r.page == Net && s.net.probeTime > lastPing) {
            lastPing = s.net.probeTime;
            ping.add(lastPing, {s.net.latency});
        }
    }

    void selectSeries(const Request& r) {
        if (!r.paused)
            s.asOf = GetTickCount64();
        if (r.page == CPU) {
            int n = 0;
            for (int minutes : {1, 5, 15})
                s.averages[n++] = history[CPU].average(s.asOf, minutes * 60000ULL);
        }
        s.visit = r.visit;
        s.view = r.page;
        s.range = r.range;
        s.alternate = r.alternate;
        if (r.page < Count) {
            auto& data = r.alternate && r.page == GPU ? vram : r.alternate && r.page == Net ? ping : history[r.page];
            data.select(s.series, s.asOf, r.range);
        } else
            s.series.points.clear();
    }

    Tick sample(const Request& r, Tick now) {
        const auto& p = r.prefs;
        if (p.archive || prior.prefs.archive)
            s.archiveOK = archive.update(p.archive, now, streams);
        bool changedPage = r.page != prior.page || r.visit != prior.visit;
        const bool changedGPU = p.graphics != prior.prefs.graphics;
        const bool changedNet = p.adapter != prior.prefs.adapter;
        applyChanges(r, changedGPU, changedNet);
        Tick next = now + 60000;
        bool sensors = p.enabled(Sensors) || r.page == Sensors;
        bool active[Count]{}, take[Count]{};
        for (int i = 0; i < Count; ++i) {
            active[i] = p.enabled(i) || r.page == i || (i == GPU && sensors);
            if (!active[i]) {
                due[i] = 0;
                s.metrics[i] = {};
                continue;
            }
            if (p.period(i) != prior.prefs.period(i) || (changedPage && (r.page == i || prior.page == i)) ||
                (i == CPU && (p.cpuTemp != prior.prefs.cpuTemp || p.cores != prior.prefs.cores)) ||
                (i == GPU &&
                 (p.gpuTemp != prior.prefs.gpuTemp || (changedPage && (r.page == Sensors || prior.page == Sensors)))) ||
                (i == Net && (p.probe != prior.prefs.probe || p.publicIp != prior.prefs.publicIp)))
                due[i] = 0;
            if (!r.paused && now >= due[i]) {
                take[i] = true;
                s.metrics[i] = {};
                due[i] = now + p.period(i) * 1000ULL;
            }
            if (!r.paused)
                next = std::min(next, due[i]);
        }
        if (!active[CPU]) {
            prev.clear();
            s.cpuTemp = missing;
        }
        if (!active[GPU]) {
            gpu.release();
            engines.release();
            s.gpuTemp = missing;
        }
        if (!active[Disk])
            disk.close();
        if (!active[Net] || r.paused)
            network.hide(p.publicIp && !changedNet && p.publicIp == prior.prefs.publicIp);
        if (take[CPU]) {
            s.cores.clear();
            s.kernel = s.ghz = missing;
            processor(r.page == CPU, p.cores);
        }
        if (take[GPU])
            graphics(r, now, (r.page == GPU && p.gpuTemp) || sensors);
        if (take[RAM])
            memory(r.page == RAM);
        if (take[Disk]) {
            s.disk = disk.read(p.volume, r.page == Disk, now);
            s.metrics[Disk] = {s.disk.read, s.disk.write};
        }
        if (take[Battery])
            battery(r.page == Battery || r.page == Sensors, now);
        if (take[Sensors] || (take[CPU] && r.page == CPU && p.cpuTemp && !sensors)) {
            s.sensors = readThermal(sensors, now);
            if (take[Sensors]) {
                if (r.page == Sensors && !take[Battery] && now >= nextPack) {
                    s.pack = readPack();
                    nextPack = now + 3000;
                }
                if (r.page == Sensors)
                    s.cpuWatts = packagePower();
                s.metrics[Sensors].value = std::max({s.sensors.cpu, s.sensors.gpu, s.gpuTemp});
            }
        }
        s.cpuTemp = p.cpuTemp && r.page == CPU ? s.sensors.cpu : missing;
        if (take[Bluetooth]) {
            bluetooth();
        }
        bool rank = !r.paused && p.rows && hasRanking(r.page);
        if (!rank || changedPage || changedGPU || changedNet || p.rows != prior.prefs.rows ||
            p.merge != prior.prefs.merge || p.rankSeconds != prior.prefs.rankSeconds) {
            if (s.ranking == GPU && r.page != GPU && !take[GPU])
                gpu.release();
            ranking.clear();
            nextRank = 0;
            s.rankWarming = false;
            s.top.clear();
            s.ranking = Closed;
            s.compressed = missing;
        }
        bool readRank = rank && now >= nextRank;
        if (take[Net]) {
            bool detail = r.page == Net;
            s.net = network.read(p.adapter, detail, p.alerts[Net] != 0, p.probe, p.publicIp, now);
            s.metrics[Net] = {s.net.down, s.net.up};
        } else if (!r.paused && network.pending()) {
            network.collect(s.net, now);
        }
        if (!r.paused && r.page == Net && s.net.probeTime > lastPing) {
            lastPing = s.net.probeTime;
            ping.add(lastPing, {s.net.latency});
        }
        if (readRank) {
            if (r.page == GPU)
                ranking.sample(s, p, r.page, now, gpu.ranking(engines));
            else
                ranking.sample(s, p, r.page, now, {});
            s.rankWarming =
                !nextRank && r.page != RAM && s.top.empty() && (r.page != Net || s.networkRank == NetworkRank::Rates);
            nextRank = now + p.rankSeconds * 1000ULL;
        }
        if (rank)
            next = std::min(next, nextRank);
        for (int i = 0; i < Count; ++i)
            if (take[i]) {
                s.history[i].add(now, s.metrics[i]);
                history[i].add(now, s.metrics[i]);
            }
        selectSeries(r);
        prior = r;
        return next;
    }
};
} // namespace
void Worker::run(HWND window) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    {
        Sampler sampler;
        {
            std::lock_guard lock(guard);
            sampler.prior.prefs = request.prefs;
        }
        Tick nextSample = 0, nextLayout = 0;
        Taskbar layout;
        for (;;) {
            Request r;
            {
                std::lock_guard lock(guard);
                if (stopping)
                    break;
                r = request;
            }
            Tick now = GetTickCount64();
            bool dock = !r.hidden && !r.prefs.floating;
            bool scan = dock && (now >= nextLayout || sampler.prior.hidden || sampler.prior.prefs.floating);
            bool measure = now >= nextSample || r != sampler.prior || sampler.network.ready();
            if (scan) {
                auto nextBar = scanTaskbar();
                if (!nextBar.canReuse(layout))
                    layout = std::move(nextBar);
                nextLayout = now + 3000;
            }
            if (measure)
                nextSample = sampler.sample(r, GetTickCount64());
            if (measure || scan) {
                {
                    std::lock_guard lock(guard);
                    if (measure)
                        latest = sampler.s;
                    if (scan)
                        bar = layout;
                }
                PostMessageW(window, updated, 0, 0);
            }
            now = GetTickCount64();
            Tick next = dock ? std::min(nextLayout, nextSample) : nextSample;
            if (sampler.network.pending())
                next = std::min(next, now + 250);
            WaitForSingleObject(changed, next > now ? DWORD(next - now) : 0);
        }
    }
    if (SUCCEEDED(com))
        CoUninitialize();
}
} // namespace trayloom
