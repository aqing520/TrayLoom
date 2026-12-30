#pragma once
#include "core/detail_cache.h"
#include <trayloom/format.h>
#include <memory>
#include <bit>

namespace trayloom {
constexpr int barHeight = 38, panelWidth = 322;
constexpr int ipv6Height = 3 * 22;
inline int panelHeight(Module m, const Prefs& p, bool showIPv6 = false) {
    constexpr int height[] = {481, 500, 457, 628, 466, 562, 508, 466};
    if (m == Settings)
        return 501;
    if (m == Dashboard)
        return 116 + std::popcount(unsigned(p.mask)) * 51;
    if (m >= Count)
        return 0;
    int extra = m == Net && showIPv6 ? ipv6Height : 0;
    return height[m] + extra + (hasRanking(m) && p.rows ? 27 + p.rows * 22 : 0);
}
inline const wchar_t* formatName(int i, int style, bool english) {
    if (english) {
        constexpr const wchar_t* extra[] = {L"",     L"VRAM",      L"Used GiB", L"Link",
                                            L"Free", L"Time left", L"Fan",      L"Count"};
        constexpr const wchar_t* labels[] = {L"Value", L"Line", L"Bars", L"Icon", L"", L"Ring", L"Label"};
        return style == Extra                                ? extra[i]
               : style == Symbol && i == Battery             ? L"Icon + %"
               : style == Numeric && (i == Net || i == Disk) ? L"Speed"
                                                             : labels[style];
    }
    constexpr const wchar_t* extra[] = {L"", L"显存", L"已用 GiB", L"链路", L"剩余空间", L"续航", L"风扇", L"连接数"};
    constexpr const wchar_t* labels[] = {L"数字", L"数字＋线", L"数字＋柱", L"图标", L"", L"圆环", L"标签"};
    return style == Extra                                ? extra[i]
           : style == Symbol && i == Battery             ? L"图标＋%"
           : style == Numeric && (i == Net || i == Disk) ? L"速率"
                                                         : labels[style];
}
struct Theme {
    unsigned bg, popup, text, muted, rule, track, blue, orange, selected;
    explicit Theme(bool dark) {
        if (dark) {
            bg = 0x262628;
            popup = 0x303033;
            text = 0xf6f6f8;
            muted = 0xb3b3bb;
            rule = 0x424246;
            track = 0x4c4c50;
            blue = 0x338ced;
            orange = 0xe76624;
            selected = 0x404044;
        } else {
            bg = 0xfafafa;
            popup = 0xffffff;
            text = 0x19191c;
            muted = 0x63636b;
            rule = 0xe1e1e6;
            track = 0xdddddf;
            blue = 0x257de0;
            orange = 0xd95c16;
            selected = 0xe7e7eb;
        }
    }
};
struct Layout {
    int width = 0;
    int left[Count]{}, right[Count]{};
    explicit Layout(const Prefs& p, bool full = false) {
        for (int i : p.order)
            if (p.enabled(i)) {
                if (i == Battery && p.hideFull && full && p.mask != (1 << Battery))
                    continue;
                left[i] = width;
                int style = p.format[i];
                int size = i == Net ? 78 : i == Disk ? 100 : i <= RAM ? 49 : 53;
                if (style == Graphic || style == Bars)
                    size += 43;
                if (style == Symbol)
                    size = i == Battery ? 76 : 34;
                if (style == Extra)
                    size = i == Disk || i == Net ? 100 : 82;
                if (style == Dial)
                    size = 47;
                if (style == Label)
                    size = 46;
                width += size + p.padding[i] + p.gap;
                right[i] = width;
            }
    }
    Module hit(int x) const {
        for (int i = 0; i < Count; ++i)
            if (left[i] <= x && x < right[i])
                return Module(i);
        return Closed;
    }
};
inline int gapX(const RECT& bar, std::vector<RECT> occupied, int width, int pad) {
    std::sort(occupied.begin(), occupied.end(), [](RECT a, RECT b) { return a.left < b.left; });
    int start = bar.left + pad;
    const int middle = bar.left + (bar.right - bar.left) / 2;
    for (const auto& r : occupied) {
        if (r.left >= middle)
            break;
        if (r.left - pad >= start + width)
            return start;
        start = std::max(start, int(r.right) + pad);
    }
    return start + width <= middle - pad ? start : -1;
}

struct Strip {
    HWND hwnd;
    Prefs prefs;
    const Snapshot& data;
    Layout layout;
    int dpi;
    bool dark, floating;
    Module hover, active;
    void draw(POINT pos, HDC print = nullptr) const;
};
enum Action {
    None = 0,
    Pin,
    Gear,
    Back,
    Close,
    Chart,
    Table,
    Previous,
    Next,
    ToDashboard,
    Pause,
    Device,
    Alternate,
    Range,
    More,
    LaunchDrive,
    CpuSensor,
    GpuSensor,
    Float,
    Join,
    Gap,
    Separator,
    LanguageZh,
    LanguageEn,
    Rows,
    RankInterval,
    Merge,
    Cores,
    Units,
    Reverse,
    Probe,
    PublicIp,
    Hotkeys,
    Startup,
    Fahrenheit,
    HideFull,
    HighBattery,
    EnergySettings,
    SaveMinutes,
    Advanced,
    ThemeChoice = 50,
    Interval = 53,
    Tab = 60,
    Toggle = 70,
    Style = 80,
    Period = 90,
    Up = 100,
    Down = 110,
    Padding = 120,
    Alert = 130,
    Visit = 140,
    CoreBar = 200
};
struct Control {
    RECT box;
    int action;
};
struct PanelState {
    Module page = Closed;
    int tab = 0, range = 0, more = 0;
    bool alternate = false, startup = false, hotkeyError = false, paused = false;
    wstring error;
    bool compactNet = false, cached = false, pinned = false, table = false, saved = true, showIPv6 = false;
    int height(const Prefs& prefs) const {
        return panelHeight(page, prefs, showIPv6) - (page == Net && compactNet ? 44 : 0);
    }
    int focus = None, hover = None, cursor = -1, tablePage = 0;
    std::vector<Control> controls;
    int hit(POINT p) const {
        for (auto& c : controls)
            if (PtInRect(&c.box, p))
                return c.action;
        return None;
    }
};
struct Panel {
    struct Resources;
    std::shared_ptr<Resources> resources;
    void release();
    void measureOption(MEASUREITEMSTRUCT& item, const wstring& label, int dpi);
    bool drawOption(const DRAWITEMSTRUCT& item, const wstring& label, int dpi, bool dark, bool last);
    void draw(HWND hwnd, HDC dc, PanelState& state, Prefs prefs, const Snapshot& s, const DetailCache& cache,
              unsigned visit, bool dark);
};
} // namespace trayloom
