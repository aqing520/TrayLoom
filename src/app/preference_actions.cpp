#include "preference_actions.h"
#include "ui/action.h"

namespace trayloom {
void applyPreference(Prefs& p, Module page, int id, int value) {
    constexpr int seconds[] = {1, 2, 5};
    if (id == LanguageZh || id == LanguageEn)
        p.english = id == LanguageEn;
    if (id == Device) {
        if (page == GPU)
            p.graphics = value;
        if (page == Net)
            p.adapter = value;
        if (page == Disk)
            p.volume = value;
    }
    if (id == SaveMinutes)
        p.archive = !p.archive;
    for (int i = 0; i < Count; ++i) {
        if (id == Toggle + i)
            p.toggle(i);
        if (id == Style + i)
            p.format[i] = value;
        if (id == Period + i)
            p.intervals[i] = value;
        if (id == Padding + i)
            p.padding[i] = value;
        if (id == Up + i && i > 0)
            std::swap(p.order[i], p.order[i - 1]);
        if (id == Down + i && i + 1 < Count)
            std::swap(p.order[i], p.order[i + 1]);
        if (id == Alert + i)
            p.alerts[i] = value;
    }
    switch (id) {
        case HighBattery:
            p.highBattery = value;
            break;
        case CpuSensor:
            p.cpuTemp = !p.cpuTemp;
            break;
        case GpuSensor:
            p.gpuTemp = !p.gpuTemp;
            break;
        case Float:
            p.floating = !p.floating;
            break;
        case Join:
            p.combined = !p.combined;
            break;
        case Gap:
            p.gap = value;
            break;
        case Separator:
            p.separator = !p.separator;
            break;
        case Rows:
            p.rows = value;
            break;
        case RankInterval:
            p.rankSeconds = value;
            break;
        case Merge:
            p.merge = !p.merge;
            break;
        case Cores:
            p.cores = !p.cores;
            break;
        case Units:
            p.bits = value != 0;
            break;
        case Reverse:
            p.reverse = !p.reverse;
            break;
        case Probe:
            p.probe = !p.probe;
            break;
        case PublicIp:
            p.publicIp = value;
            break;
        case Fahrenheit:
            p.fahrenheit = value != 0;
            break;
        case HideFull:
            p.hideFull = !p.hideFull;
            break;
        case Hotkeys:
            p.hotkeys = !p.hotkeys;
            break;
        default:
            break;
    }
    if (id >= ThemeChoice && id < Interval)
        p.theme = id - ThemeChoice;
    if (id >= Interval && id < Interval + 3)
        p.seconds = seconds[id - Interval];
}
} // namespace trayloom
