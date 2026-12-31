#pragma once
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include <trayloom/device_data.h>
#include <trayloom/network_data.h>

namespace trayloom {
using std::wstring;
using Tick = ULONGLONG;
enum Module { CPU, GPU, RAM, Net, Disk, Battery, Sensors, Bluetooth, Count, Settings, Dashboard, Closed };
constexpr wchar_t const* names[] = {L"CPU",    L"GPU",  L"内存", L"网络", L"磁盘",    L"电池",
                                    L"传感器", L"蓝牙", L"",     L"设置", L"系统概览"};
constexpr wchar_t const* tags[] = {L"CPU", L"GPU", L"RAM", L"NET", L"I/O", L"BAT", L"TEMP", L"BT"};
constexpr double missing = -1;
enum Format { Numeric, Graphic, Bars, Symbol, Extra, Dial, Label, Power, BatteryIcon, Fps, FormatCount };
// Keep stored style numbers intact when a legacy presentation no longer has a chart.
inline int displayStyle(int module, int style) {
    if (module == Bluetooth && (style == Graphic || style == Bars))
        return Numeric;
    if (module == Battery && style == Numeric)
        return Symbol;
    return style;
}
inline bool validStyle(int i, int style) {
    return style >= 0 && style < FormatCount && (style != Power || i == Sensors) &&
           (style != BatteryIcon || i == Battery) && (style != Fps || i == GPU) &&
           !(style == Dial && (i == Net || i == Sensors)) && !(i == CPU && style == Extra);
}

constexpr int spans[] = {1, 2, 3, 5, 10, 30, 60, 360, 720, 1440};
constexpr int defaultRange = 5;
constexpr Tick trendWindow = spans[defaultRange] * 60000ULL;
constexpr Tick trendStep = 10000;
constexpr Tick trendGap(int periodSeconds) {
    return std::max(trendStep, Tick(periodSeconds) * 1000) * 19 / 10;
}
constexpr const wchar_t* rangeLabels[] = {L"1 分钟", L"2 分钟", L"3 分钟", L"5 分钟", L"10 分钟",
                                          L"30 分钟", L"1 小时", L"6 小时", L"12 小时", L"24 小时"};
constexpr int frequencies[] = {0, 1, 2, 5, 10, 15, 30, 60};
constexpr int minimumPeriod(int i) {
    return i == Bluetooth ? 15 : i == Sensors ? 2 : 1;
}
struct Prefs {
    int mask = (1 << CPU) | (1 << GPU) | (1 << RAM) | (1 << Net), seconds = 1, theme = 0;
    std::array<int, Count> order{CPU, GPU, RAM, Net, Disk, Battery, Sensors, Bluetooth};
    std::array<int, Count> format{Numeric, Numeric, Numeric, Numeric, Numeric, Symbol};
    std::array<int, Count> intervals{0, 0, 0, 0, 0, 5, 5, 30}, padding{};
    int gap = 0, rows = 5, rankSeconds = 2, volume = 0, adapter = 0, graphics = 0;
    bool archive = false, combined = false, separator = false, merge = true, cores = true, hotkeys = false;
    bool probe = false, hideFull = false;
    int publicIp = IpRegion, overlay = 1;
    bool trackFps() const { return enabled(GPU) && format[GPU] == Fps; }
    bool floating = false, cpuTemp = true, gpuTemp = true, english = true;
    const wchar_t* tr(const wchar_t* zh, const wchar_t* en) const { return english ? en : zh; }
    const wchar_t* name(int i) const {
        constexpr const wchar_t* en[] = {L"CPU",     L"GPU",       L"Memory", L"Network",  L"Disk",    L"Battery",
                                         L"Sensors", L"Bluetooth", L"",       L"Settings", L"Overview"};
        return tr(names[i], en[i]);
    }
    const wchar_t* rangeLabel(int i) const {
        constexpr const wchar_t* en[] = {L"1 min", L"2 min", L"3 min", L"5 min", L"10 min",
                                         L"30 min", L"1 h", L"6 h", L"12 h", L"24 h"};
        static_assert(std::size(spans) == std::size(en) && std::size(spans) == std::size(rangeLabels));
        return tr(rangeLabels[i], en[i]);
    }
    int period(int i) const { return std::max(minimumPeriod(i), intervals[i] ? intervals[i] : seconds); }
    bool enabled(int i) const { return (mask & (1 << i)) != 0; }
    void toggle(int i) {
        if (mask != (1 << i))
            mask ^= 1 << i;
    }
    bool operator==(const Prefs&) const = default;
};
struct Reading {
    double value = missing, other = missing;
};
struct Point {
    Tick ms;
    Reading r;
    Reading low{}, high{};
};
struct Series {
    std::vector<Point> points;
    unsigned restored = 0;
    unsigned count() const { return unsigned(points.size()); }
    const Point& at(unsigned back) const { return points[points.size() - 1 - back]; }
    bool connected(unsigned older, Tick gap) const {
        if (older >= count() - restored)
            gap = std::max<Tick>(gap, 125000);
        return at(older - 1).ms - at(older).ms <= gap;
    }
};
struct Counters {
    Tick in, out;
};
inline Reading delta(Counters old, Counters now, Tick ms) {
    if (!ms || now.in < old.in || now.out < old.out)
        return {};
    return {(now.in - old.in) * 1000. / ms, (now.out - old.out) * 1000. / ms};
}
struct ProcessId {
    DWORD pid = 0;
    LONGLONG created = 0;
    bool operator==(const ProcessId&) const = default;
};
struct ProcessInstance {
    ProcessId id;
    double value, upload;
};
struct Process {
    wstring name;
    double value = 0, upload = 0;
    std::vector<ProcessInstance> members;
    void add(ProcessInstance instance) {
        value += instance.value;
        upload += instance.upload;
        members.push_back(instance);
    }
    const ProcessInstance* find(ProcessId id) const {
        if (!id.pid)
            return nullptr;
        for (const auto& member : members)
            if (member.id == id)
                return &member;
        return nullptr;
    }
};
struct Pack {
    wstring name;
    double charge = missing, full = missing, design = missing, cycles = missing;
    double volts = missing, watts = missing, temp = missing;
    bool charging = false, discharging = false;
    double minutes() const {
        return charging && watts > 0 && full >= charge && charge >= 0 ? (full - charge) * .06 / watts : missing;
    }
};
struct Thermal {
    double cpu = missing, gpu = missing, fan0 = missing, fan1 = missing;
    Caption source, status;
    std::vector<std::pair<wstring, wstring>> extra;
};
enum class NetworkRank { Unavailable, Connections, Rates };
enum class Engine { Graphics, Compute, Copy, Encode, Decode, Other, Count };
struct CoreInfo {
    unsigned physical = 0;
    int efficiency = -1;
};
struct CpuTopology {
    std::vector<CoreInfo> logical;
    unsigned physical = 0;
    int slow = -1, fast = -1;
    bool hybrid() const { return slow >= 0 && fast > slow; }
    double coreAverage(const std::vector<double>& load, size_t index) const {
        if (index >= logical.size() || logical.size() != load.size())
            return missing;
        double sum = 0;
        int n = 0;
        for (size_t i = 0; i < load.size(); ++i) {
            if (logical[i].physical == logical[index].physical && load[i] >= 0) {
                sum += load[i];
                ++n;
            }
        }
        return n ? sum / n : missing;
    }
};
inline bool hasRanking(Module page) {
    return page == CPU || page == GPU || page == RAM || page == Net || page == Disk;
}

struct FpsData {
    DWORD pid = 0;
    double current = missing, average = missing, low = missing, ms = missing;
    std::vector<Point> points;
    bool denied = false;
    wstring name;
};
struct Frame {
    FpsData fps;
    unsigned visit = 0;
    int adapter = 0, graphics = 0, volume = 0;
    bool rankWarming = false;
    NetworkRank networkRank = NetworkRank::Unavailable;
    CpuTopology topology;
    std::array<double, size_t(Engine::Count)> engineLoad{missing, missing, missing, missing, missing, missing};
    std::array<Reading, Count> metrics{};
    Series series;
    int range = defaultRange;
    Module view = Closed;
    bool alternate = false;
    wstring cpuName, gpuName;
    std::vector<wstring> gpuNames;
    int gpuIndex = 0;
    double gpuFan = missing;
    std::array<double, 3> averages{missing, missing, missing};
    double cache = missing, paged = missing, nonpaged = missing, pagefile = missing, pageLimit = missing,
           compressed = missing;
    Thermal sensors;
    Pack pack;
    DiskData disk;
    NetworkData net;
    std::vector<BluetoothDevice> devices;
    Tick asOf = 0;
    bool paused = false, archiveOK = true;
    int connected = 0;
    double cpuWatts = missing;
    double cpuTemp = missing, gpuTemp = missing, ghz = missing, kernel = missing;
    double vram = missing, vramTotal = missing, watts = missing, mhz = missing;
    double ram = missing, ramTotal = missing, committed = missing, commitLimit = missing;
    SYSTEM_POWER_STATUS power{};
    bool noBattery() const { return power.BatteryFlag != 255 && (power.BatteryFlag & 128) != 0; }
    std::vector<double> cores;
    std::vector<Process> top;
    Module ranking = Closed;
};
struct Snapshot : Frame {
    std::array<Series, Count> history{};
};
} // namespace trayloom
