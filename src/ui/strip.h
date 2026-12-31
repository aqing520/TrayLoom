#pragma once
#include <trayloom/model.h>
#include <cmath>

namespace trayloom {
constexpr int barHeight = 38;
struct SensorReadings {
    double first, second;
    static bool valid(double value) { return value >= 0 && std::isfinite(value); }
    SensorReadings(const Frame& data, int style) {
        const auto& t = data.sensors;
        if (style == Extra) {
            first = t.fan0;
            second = t.fan1;
            if (!valid(first))
                first = data.gpuFan;
            else if (!valid(second))
                second = data.gpuFan;
        } else if (style == Power) {
            first = data.cpuWatts;
            second = data.watts;
        } else {
            first = t.cpu;
            second = valid(data.gpuTemp) ? data.gpuTemp : t.gpu;
        }
    }
    bool empty() const { return !valid(first) && !valid(second); }
};
struct Layout {
    static constexpr int graphWidth = 43;
    int width = 0;
    int left[Count]{}, right[Count]{};
    explicit Layout(const Prefs& p, bool full = false, bool noBattery = false, const Frame* data = nullptr) {
        for (int i : p.order)
            if (p.enabled(i)) {
                if (i == Battery && (noBattery || (p.hideFull && full && p.mask != (1 << Battery))))
                    continue;
                const int style = displayStyle(i, p.format[i]);
                if (i == Sensors && data && (style == Extra || style == Numeric || style == Power) &&
                    SensorReadings(*data, style).empty())
                    continue;
                left[i] = width;
                constexpr int numeric[] = {49, 49, 49, 78, 78, 66, 76, 58};
                constexpr int extra[] = {82, 82, 82, 100, 100, 82, 64, 58};
                int size = numeric[i];
                if (style == Graphic || style == Bars)
                    size = (i == Sensors || i == Battery ? 53 : numeric[i]) + graphWidth;
                else if (style == Symbol || style == BatteryIcon)
                    size = i == Battery && style == Symbol ? 66 : 34;
                else if (style == Extra)
                    size = extra[i];
                else if (style == Dial)
                    size = 47;
                else if (style == Label)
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
} // namespace trayloom
