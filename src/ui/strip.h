#pragma once
#include <trayloom/model.h>

namespace trayloom {
constexpr int barHeight = 38;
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
} // namespace trayloom
