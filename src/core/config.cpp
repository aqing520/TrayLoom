#include "config.h"
#include "platform/paths.h"
#include <type_traits>

namespace trayloom {
namespace {
template <class F> void fields(Prefs& p, F field) {
    field(L"Modules", p.mask);
    field(L"Interval", p.seconds);
    field(L"Theme", p.theme);
    field(L"Floating", p.floating);
    field(L"CpuTemp", p.cpuTemp);
    field(L"GpuTemp", p.gpuTemp);
    field(L"English", p.english);
    field(L"SaveMinutes", p.archive);
    field(L"Combined", p.combined);
    field(L"Gap", p.gap);
    field(L"Separator", p.separator);
    field(L"Rows", p.rows);
    field(L"RankSeconds", p.rankSeconds);
    field(L"Merge", p.merge);
    field(L"Cores", p.cores);
    field(L"Hotkeys", p.hotkeys);
    field(L"Fahrenheit", p.fahrenheit);
    field(L"Bits", p.bits);
    field(L"DownloadFirst", p.reverse);
    field(L"GatewayTest", p.probe);
    field(L"PublicIp", p.publicIp);
    field(L"Volume", p.volume);
    field(L"Adapter", p.adapter);
    field(L"Graphics", p.graphics);
    field(L"HideFull", p.hideFull);
    field(L"HighBattery", p.highBattery);
    for (int i = 0; i < Count; ++i) {
        auto k = std::to_wstring(i);
        field(L"Position" + k, p.order[i]);
        field(L"Style" + k, p.format[i]);
        field(L"Period" + k, p.intervals[i]);
        field(L"Padding" + k, p.padding[i]);
        field(L"Alert" + k, p.alerts[i]);
    }
}
} // namespace

Config::Config() = default;
wstring Config::filename() const {
    return path ? *path : dataPath(L"TrayLoom.ini");
}
Config::Config(wstring filename) : path(std::move(filename)) {
}

Prefs Config::load() const {
    Prefs p;
    const auto file = filename();
    UserFileAccess access;
    if (!access || file.empty())
        return p;
    if (GetPrivateProfileIntW(L"TrayLoom", L"Charts", 0, file.c_str())) {
        for (int i : {CPU, GPU, RAM, Battery})
            p.format[i] = Graphic;
    }
    fields(p, [&](const wstring& key, auto& value) {
        int v = int(GetPrivateProfileIntW(L"TrayLoom", key.c_str(), int(value), file.c_str()));
        if constexpr (std::is_same_v<decltype(value), bool&>)
            value = v == 1;
        else
            value = v;
    });
    if (p.publicIp != IpOnly && p.publicIp != IpRegion)
        p.publicIp = IpOff;
    p.mask &= (1 << Count) - 1;
    if (!p.mask)
        p.mask = Prefs{}.mask;
    if (p.seconds != 2 && p.seconds != 5)
        p.seconds = 1;
    p.theme = std::clamp(p.theme, 0, 2);
    p.gap = std::clamp(p.gap, 0, 12);
    p.volume = std::clamp(p.volume, 0, 26);
    p.adapter = std::max(0, p.adapter);
    p.graphics = std::clamp(p.graphics, 0, 64);
    p.rows = std::clamp(p.rows, 0, 8);
    p.rankSeconds = std::clamp(p.rankSeconds, 1, 60);
    p.highBattery = std::clamp(p.highBattery, 0, 100);
    auto order = p.order;
    std::sort(order.begin(), order.end());
    if (order != Prefs{}.order)
        p.order = Prefs{}.order;
    for (int i = 0; i < Count; ++i) {
        if (!validStyle(i, p.format[i]))
            p.format[i] = Numeric;
        p.padding[i] = std::clamp(p.padding[i], 0, 16);
        p.intervals[i] = std::clamp(p.intervals[i], 0, 60);
        p.alerts[i] = std::clamp(p.alerts[i], 0, 100);
    }
    return p;
}

bool Config::save(Prefs p) const {
    const auto file = filename();
    UserFileAccess access;
    if (!access || file.empty())
        return false;
    wstring entries;
    fields(p, [&](const wstring& key, int value) {
        entries += key + L"=" + std::to_wstring(value);
        entries += L'\0';
    });
    return WritePrivateProfileSectionW(L"TrayLoom", entries.c_str(), file.c_str()) != FALSE;
}

bool Config::prepareUpdate(const Prefs& current, bool saved) const {
    const auto file = filename();
    if (file.empty())
        return false;
    bool write = !saved;
    if (saved) {
        UserFileAccess access;
        if (!access)
            return false;
        auto attrs = GetFileAttributesW(file.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND)
                return false;
            // Keep this version's defaults even if the next version changes them.
            write = true;
        } else if (attrs & FILE_ATTRIBUTE_DIRECTORY)
            return false;
    }
    // Never replace a configuration restored externally while the app was open.
    Config target(file);
    return (!write || target.save(current)) && target.load() == current;
}

} // namespace trayloom
