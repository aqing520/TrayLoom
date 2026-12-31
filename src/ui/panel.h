#pragma once
#include "action.h"
#include "platform/update.h"
#include "platform/startup.h"
#include <trayloom/model.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>

namespace trayloom {
class DetailCache;
constexpr int panelWidth = 322;
inline int panelHeight(Module m, const Prefs& p) {
    constexpr int height[] = {450, 476, 431, 550, 432, 501, 199, 118};
    if (m == Settings)
        return 501;
    if (m == Dashboard)
        return 82 + std::popcount(unsigned(p.mask)) * 51;
    if (m >= Count)
        return 0;
    int extra = m == CPU && !p.cores ? -78 : 0;
    if (m == GPU && p.trackFps())
        extra += 132;
    return height[m] + extra + (hasRanking(m) && p.rows ? 27 + p.rows * 22 : 0);
}
inline const wchar_t* formatName(int i, int style, bool english) {
    if (style == Fps)
        return L"FPS";
    if (style == BatteryIcon)
        return english ? L"Icon only" : L"仅图标";
    if (style == Power)
        return english ? L"Power" : L"功耗";
    if (i == Sensors && style == Numeric)
        return english ? L"Temp" : L"温度";
    if (i == Bluetooth && style == Numeric)
        return english ? L"Battery" : L"电量";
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
struct Control {
    RECT box;
    int action;
};
struct PageSlice {
    int pages, page, first, rows;
    PageSlice(int count, int size, int selected)
        : pages(std::max(1, (count + size - 1) / size)), page(selected % pages), first(page * size),
          rows(std::min(size, count - first)) {}
};
struct SensorLayout {
    static bool valid(double value) { return value >= 0 && std::isfinite(value); }
    static constexpr int rowHeight = 24, groupSpacing = 29;
    double gpu;
    PageSlice extra;
    int chartTop, height;
    SensorLayout(const Frame& f, int more)
        : gpu(valid(f.gpuTemp) ? f.gpuTemp : f.sensors.gpu), extra(int(f.sensors.extra.size()), 3, more) {
        int temperatures = valid(f.sensors.cpu) + valid(gpu);
        bool hasHistory = !temperatures && f.view == Sensors &&
                          std::any_of(f.series.points.begin(), f.series.points.end(),
                                      [](const auto& pt) { return valid(pt.r.value); });
        chartTop = temperatures || hasHistory ? 95 + rowHeight * temperatures : 0;
        height = chartTop ? chartTop + 104 : 46;
        for (int count : {valid(f.sensors.fan0) + valid(f.sensors.fan1) + valid(f.gpuFan),
                          valid(f.cpuWatts) + valid(f.watts), extra.rows})
            if (count)
                height += groupSpacing + rowHeight * count;
        if (height == 46)
            height = 118;
    }
};
struct PanelState {
    Module page = Closed;
    int tab = 0, range = defaultRange, more = 0;
    startup::State logon;
    update::Status updateStatus = update::Status::Idle;
    wstring latest;
    ProcessId selectedProcess, pressedProcess;
    std::array<ProcessId, 8> paintedRows{};
    int pressedRow = None;
    bool alternate = false, hotkeyError = false, paused = false;
    wstring error;
    bool compactNet = false, cached = false, pinned = false, saved = true;
    Module fittedPage = Closed;
    int detailHeight = 0;
    void fit(const Frame& frame) {
        fittedPage = page;
        detailHeight = 0;
        if (page == Net)
            compactNet = !frame.net.wireless || (frame.net.localReady && frame.net.wifi.quality < 0);
        else if (page == Battery && frame.noBattery())
            detailHeight = 118;
        else if (page == Sensors)
            detailHeight = SensorLayout(frame, more).height;
        else if (page == Bluetooth && !frame.devices.empty())
            detailHeight = 83 + PageSlice(int(frame.devices.size()), 5, more).rows * 44;
    }
    int height(const Prefs& prefs) const {
        return page == fittedPage && detailHeight ? detailHeight
                                                  : panelHeight(page, prefs) - (page == Net && compactNet ? 44 : 0);
    }
    int focus = None, hover = None, cursor = -1;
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
