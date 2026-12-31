#include "selection.h"
#include <trayloom/format.h>

namespace trayloom {
static wstring processUsage(Module page, NetworkRank mode, const Prefs& prefs, const ProcessInstance& member) {
    if (page == RAM)
        return num(member.value / 1048576, 1, L" MiB");
    if (page == Disk)
        return rate(member.value);
    if (page == Net)
        return mode == NetworkRank::Rates
                   ? L"↓ " + rate(member.value, prefs.bits) + L"  ↑ " + rate(member.upload, prefs.bits)
                   : num(member.value, 0, L" TCP");
    return percent(member.value, 1);
}

Selection processOptions(const Process& row, Module page, NetworkRank mode, const Prefs& prefs) {
    Selection options;
    options.current = -1;
    for (int i = 0; i < int(row.members.size()); ++i) {
        const auto& member = row.members[i];
        options.add(i, L"PID " + std::to_wstring(member.id.pid) + L"   ·   " + processUsage(page, mode, prefs, member));
    }
    std::stable_sort(options.items.begin(), options.items.end(), [&](const auto& a, const auto& b) {
        const auto& x = row.members[a.first];
        const auto& y = row.members[b.first];
        if (page == Net && mode == NetworkRank::Rates)
            return x.value + x.upload > y.value + y.upload;
        return x.value > y.value;
    });
    return options;
}

Selection selectionFor(int id, const Prefs& p, const PanelState& ui, const Frame& s) {
    Selection menu;
    auto off = p.tr(L"关闭", L"Off");
    auto automatic = p.tr(L"默认", L"Auto");
    auto seconds = p.tr(L" 秒", L" s");
    if (id == Range) {
        menu.current = ui.range;
        for (int i = 0; i < int(std::size(spans)); ++i)
            menu.add(i, p.rangeLabel(i));
    } else if (id == Device) {
        if (ui.page == GPU) {
            menu.current = p.graphics;
            menu.add(0, p.tr(L"自动", L"Auto"));
            for (int i = 0; i < int(s.gpuNames.size()); ++i)
                menu.add(i + 1, L"GPU " + num(i + 1) + L" · " + s.gpuNames[i]);
        } else if (ui.page == Net) {
            menu.current = p.adapter;
            menu.add(0, p.tr(L"自动汇总", L"All active"));
            for (auto& [index, name] : s.net.adapters)
                menu.add(int(index), num(index) + L" · " + name);
        } else if (ui.page == Disk) {
            menu.current = p.volume;
            menu.add(0, p.tr(L"全盘读写 / 系统卷容量", L"All I/O / System volume space"));
            for (int v : s.disk.volumes)
                menu.add(v, wstring(1, wchar_t(L'A' + v - 1)) + L":");
        }
    } else if (id == More) {
        if (ui.page == Net) {
            const auto& n = s.net;
            const std::vector<wstring>* longest = &n.address.v4;
            for (auto entry : {&n.address, &n.gateway, &n.dns}) {
                if (entry->v4.size() > longest->size())
                    longest = &entry->v4;
                if (ui.showIPv6 && entry->v6.size() > longest->size())
                    longest = &entry->v6;
            }
            for (int i = 0; i < int(longest->size()); ++i)
                menu.add(i, num(i + 1) + L" · " + (*longest)[i]);
        } else if (ui.page == Sensors || ui.page == Bluetooth) {
            bool sensors = ui.page == Sensors;
            int step = sensors ? 3 : 5;
            int count = int(sensors ? s.sensors.extra.size() : s.devices.size());
            for (int i = 0; i < count; i += step) {
                auto& first = sensors ? s.sensors.extra[i].first : s.devices[i].name;
                menu.add(i / step, num(i + 1) + L"–" + num(std::min(count, i + step)) + L" · " + first);
            }
        }
        menu.current = ui.more % std::max(1, int(menu.items.size()));
    } else if (id >= Style && id < Style + int(Count)) {
        int i = id - Style;
        menu.current = p.format[i];
        for (int v = 0; v < FormatCount; ++v)
            if (validStyle(i, v))
                menu.add(v, formatName(i, v, p.english));
    } else if (id >= Period && id < Period + int(Count)) {
        int i = id - Period;
        menu.current = p.intervals[i];
        for (int v : frequencies)
            if (!v || v >= minimumPeriod(i))
                menu.add(v, v ? num(v, 0, seconds) : automatic);
    } else if (id >= Padding && id < Padding + int(Count)) {
        menu.current = p.padding[id - Padding];
        for (int v : {0, 4, 8, 12, 16})
            menu.add(v, L"+" + num(v, 0, L" DIP"));
    } else if (id == HighBattery || (id >= Alert && id < Alert + int(Count))) {
        int i = id == HighBattery ? Count : id - Alert;
        menu.current = i == Count ? p.highBattery : p.alerts[i];
        menu.add(0, off);
        if (i == Net)
            menu.add(1, p.tr(L"开启", L"On"));
        else {
            bool low = i == Battery || i == Bluetooth;
            for (int v = low ? 10 : i == Count ? 75 : 70; v <= (low ? 30 : 100); v += 5)
                menu.add(v, i == Sensors ? degrees(v, p.fahrenheit) : percent(v));
        }
    } else if (id == Gap) {
        menu.current = p.gap;
        for (int v : {0, 2, 4, 6, 8, 12})
            menu.add(v, num(v, 0, L" DIP"));
    } else if (id == Rows) {
        menu.current = p.rows;
        menu.add(0, off);
        for (int v : {3, 5, 8})
            menu.add(v, num(v, 0, p.tr(L" 行", L" rows")));
    } else if (id == RankInterval) {
        menu.current = p.rankSeconds;
        for (int v : {1, 2, 5, 10, 15})
            menu.add(v, num(v, 0, seconds));
    } else if (id == Units) {
        menu.current = p.bits;
        menu.add(0, L"B/s");
        menu.add(1, L"bit/s");
    } else if (id == Fahrenheit) {
        menu.current = p.fahrenheit;
        menu.add(0, p.tr(L"摄氏 °C", L"Celsius °C"));
        menu.add(1, p.tr(L"华氏 °F", L"Fahrenheit °F"));
    } else if (id == PublicIp) {
        menu.current = p.publicIp;
        menu.add(IpOff, off);
        menu.add(IpOnly, p.tr(L"仅 IP · ipify", L"IP only · ipify"));
        menu.add(IpRegion, p.tr(L"IP 和地区 · Cloudflare", L"IP and region · Cloudflare"));
    }
    return menu;
}
} // namespace trayloom
