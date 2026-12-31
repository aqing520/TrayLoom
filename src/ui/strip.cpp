#include "strip.h"
#include "theme.h"
#include <trayloom/format.h>

namespace trayloom {
namespace {
unsigned blend(unsigned foreground, unsigned background, unsigned a) {
    unsigned result = 0;
    for (int n : {0, 8, 16}) {
        auto channel = (((foreground >> n) & 255) * a + ((background >> n) & 255) * (255 - a) + 127) / 255;
        result |= channel << n;
    }
    return result;
}
bool rounded(int x, int y, int width, int height, int radius) {
    if (x < 0 || y < 0 || x >= width || y >= height)
        return false;
    int dx = std::max(0, radius - std::min(x, width - 1 - x));
    int dy = std::max(0, radius - std::min(y, height - 1 - y));
    return dx * dx + dy * dy <= radius * radius;
}
// Icon coordinates are in DIPs relative to the icon centre.
bool stroke(double x, double y, double ax, double ay, double bx, double by, double radius) {
    const double dx = bx - ax, dy = by - ay;
    const double t = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0., 1.);
    x -= ax + t * dx;
    y -= ay + t * dy;
    return x * x + y * y <= radius * radius;
}
bool bluetoothMark(double x, double y) {
    y = std::abs(y);
    return (std::abs(x) <= .85 && y <= 10) || stroke(x, y, 0, 10, 6, 5, .85) || stroke(x, y, 0, 0, 6, 5, .85) ||
           stroke(x, y, 0, 0, -5, 4.2, .85);
}
bool fanMark(double x, double y) {
    const double r = x * x + y * y;
    if (r < 2 || (r > 35 && r <= 45))
        return true;
    if (r < 4 || r > 29)
        return false;
    // Four swept blades.
    for (int k = 0; k < 4; ++k) {
        double u = x - 1.1, v = y - 3;
        if (u * u * .45 + v * v * .19 < 1)
            return true;
        const double oldX = x;
        x = y;
        y = -oldX;
    }
    return false;
}
bool batteryMark(double x, double y, double level, bool charging) {
    if (x >= 13 && x <= 15 && std::abs(y) <= 2.5)
        return true;
    double dx = std::max(0., std::abs(x) - 8), dy = std::max(0., std::abs(y) - 3);
    const double r = dx * dx + dy * dy;
    if (r > 12.25)
        return false;
    if (r >= 5.29)
        return true;
    return r <= 1.44 && x < -9.2 + 18.4 * level && !(charging && std::abs(x) < 4);
}
bool lightning(double x, double y) {
    if (y > 0) {
        x = -x;
        y = -y;
    }
    return y >= -7 && x >= -4 - .8 * y && x <= .8 - .16 * y;
}
} // namespace
void Strip::draw(POINT pos, HDC print) const {
    auto px = [&](int v) { return MulDiv(v, dpi, 96); };
    const int w = px(layout.width), h = px(barHeight);
    if (w <= 0 || h <= 0)
        return;
    Theme theme(dark);
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    unsigned* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
    if (!bitmap) {
        DeleteDC(dc);
        return;
    }
    HGDIOBJ original = SelectObject(dc, bitmap);
    memset(pixels, 0, size_t(w) * h * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    auto font = [&](int size, const wchar_t* face) {
        return CreateFontW(-px(size), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
    };
    auto uiFont = [&](int size) {
        // GDI can silently substitute a different family for an unavailable optical size.
        auto face = size <= 12 ? L"Segoe UI Variable Small" : L"Segoe UI Variable Text";
        HFONT f = font(size, face);
        auto previous = SelectObject(dc, f);
        wchar_t actual[LF_FACESIZE]{};
        GetTextFaceW(dc, LF_FACESIZE, actual);
        SelectObject(dc, previous);
        if (lstrcmpiW(actual, face) == 0)
            return f;
        DeleteObject(f);
        return font(size, L"Segoe UI");
    };
    HFONT small = uiFont(11), big = uiFont(14), digits = uiFont(12);
    HFONT icon = font(18, L"Segoe MDL2 Assets");
    auto oldFont = SelectObject(dc, small);
    auto pen = CreatePen(PS_SOLID, std::max(1, px(1)), RGB(255, 255, 255));
    auto oldPen = SelectObject(dc, pen);
    auto text = [&](HFONT f, const wstring& str, int x, int y, int width, int height, UINT align = DT_CENTER) {
        RECT r{px(x), px(y), px(x + width), px(y + height)};
        SelectObject(dc, f);
        DrawTextW(dc, str.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | align);
    };
    auto segment = [&](int x, int y, int xx, int yy) {
        MoveToEx(dc, px(x), px(y), nullptr);
        LineTo(dc, px(xx), px(yy));
    };
    // Supersample only the icon bounds into the same coverage mask as GDI text.
    auto mark = [&](int cx, int cy, int halfWidth, int halfHeight, auto shape) {
        GdiFlush();
        const double scale = 96. / dpi;
        for (int y = std::max(0, px(cy - halfHeight)); y < std::min(h, px(cy + halfHeight)); ++y)
            for (int x = std::max(0, px(cx - halfWidth)); x < std::min(w, px(cx + halfWidth)); ++x) {
                unsigned count = 0;
                for (int sy = 0; sy < 4; ++sy)
                    for (int sx = 0; sx < 4; ++sx)
                        count += shape((x + (sx + .5) / 4) * scale - cx, (y + (sy + .5) / 4) * scale - cy);
                if (count)
                    pixels[y * w + x] = (255 * count + 8) / 16;
            }
    };
    for (int i : prefs.order)
        if (layout.right[i]) {
            int l = layout.left[i], r = layout.right[i], style = displayStyle(i, prefs.format[i]);
            int inset = (prefs.padding[i] + prefs.gap) / 2;
            int x0 = px(l), x1 = px(r);
            if (prefs.separator && l)
                segment(l, 8, l, 30);
            l += inset;
            r -= inset;
            bool graph = style == Graphic || style == Bars;
            int end = r - (graph ? Layout::graphWidth : 0);
            auto v = data.metrics[i];
            bool pair = (i == Net || i == Disk) && (style == Numeric || graph);
            const bool battery = i == Battery && (style == Symbol || style == BatteryIcon);
            const bool charging = battery && data.power.BatteryFlag != 255 && (data.power.BatteryFlag & 8);
            const bool bluetooth = i == Bluetooth && (style == Numeric || style == Extra || style == Symbol);
            const bool sensors = i == Sensors && (style == Numeric || style == Extra || style == Power);
            const int centre = (l + end) / 2;
            if (pair) {
                for (int row : {0, 1}) {
                    const int mid = row ? 26 : 10;
                    const bool other = i == Net ? row == 0 : row == 1;
                    auto [number, unit] = speed(other ? v.other : v.value);
                    if (i == Disk)
                        text(digits, row ? L"W" : L"R", l + 1, mid - 9, 16, 18);
                    text(digits, number, l + 17, mid - 9, 25, 18, DT_RIGHT);
                    text(digits, unit, l + 45, mid - 9, end - l - 45, 18, DT_LEFT);
                }
            } else if (battery) {
                const int cx = style == BatteryIcon ? centre - 2 : centre - 17;
                const double level = std::clamp(v.value / 100., 0., 1.);
                mark(cx, 19, 16, 10, [&](double x, double y) {
                    return batteryMark(x, y, level, charging) || (charging && lightning(x * 1.25, y * 1.25));
                });
                if (style != BatteryIcon)
                    text(digits, percent(v.value), centre, 10, 32, 18);
            } else if (bluetooth) {
                if (style == Symbol)
                    mark(centre, 19, 8, 12, bluetoothMark);
                else {
                    auto value = style == Extra || v.value < 0 ? num(data.connected) : percent(v.value);
                    SelectObject(dc, digits);
                    SIZE extent{};
                    GetTextExtentPoint32W(dc, value.c_str(), int(value.size()), &extent);
                    const int start = centre - (5 + MulDiv(extent.cx, 96, dpi)) / 2;
                    mark(start, 19, 8, 12, bluetoothMark);
                    text(digits, value, start + 11, 10, end - start - 11, 18, DT_LEFT);
                }
            } else if (sensors) {
                const bool fans = style == Extra;
                const bool power = style == Power;
                const SensorReadings readings(data, style);
                const bool both = SensorReadings::valid(readings.first) && SensorReadings::valid(readings.second);
                for (int row : {0, 1}) {
                    double value = row ? readings.second : readings.first;
                    if (!SensorReadings::valid(value))
                        continue;
                    const int mid = both ? (row ? 26 : 10) : 19;
                    if (fans) {
                        mark(l + 12, mid, 8, 8, fanMark);
                        text(digits, num(value), l + 22, mid - 9, end - l - 26, 18, DT_RIGHT);
                        continue;
                    } else
                        text(digits, row ? L"GPU" : L"CPU", l + 2, mid - 9, 28, 18);
                    const int split = end - 22;
                    text(digits, num(value), l + 26, mid - 9, split - l - 29, 18, DT_RIGHT);
                    text(digits, power ? L"W" : L"°C", split, mid - 9, end - split, 18, DT_LEFT);
                }
            } else if (style == Symbol) {
                constexpr const wchar_t* glyph[] = {L"\xe9d9", L"\xe7f4", L"\xe964", L"\xe968",
                                                    L"\xeda2", L"\xe83f", L"\xe9ca", L"\xe702"};
                text(icon, glyph[i], l, 0, end - l, 38);
            } else if (style == Label)
                text(small, tags[i], l, 0, end - l, 38);
            else if (style == Dial) {
                auto level = fraction(data, i);
                int cx = (l + r) / 2;
                text(small, tags[i], l, 0, r - l, 14);
                auto dot = [&](int n) {
                    double a = n * .062831853;
                    return POINT{px(cx) + LONG(px(10) * sin(a)), px(25) - LONG(px(10) * cos(a))};
                };
                auto start = dot(0);
                auto track = CreatePen(PS_SOLID, std::max(1, px(2)), RGB(85, 85, 85));
                SelectObject(dc, track);
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                Ellipse(dc, px(cx) - px(10), px(25) - px(10), px(cx) + px(10) + 1, px(25) + px(10) + 1);
                auto arc = CreatePen(PS_SOLID, std::max(1, px(2)), RGB(255, 255, 255));
                SelectObject(dc, arc);
                MoveToEx(dc, start.x, start.y, nullptr);
                for (int n = 1; n <= level && n <= 100; ++n) {
                    auto pt = dot(n);
                    LineTo(dc, pt.x, pt.y);
                }
                SelectObject(dc, pen);
                DeleteObject(arc);
                DeleteObject(track);
                if (level <= 0)
                    text(small, num(level), l, 15, r - l, 20);
            } else {
                wstring title = tags[i], number = single(data, i, prefs);
                if (i == GPU && style == Fps && !data.fps.denied && data.fps.current >= 0 &&
                    std::isfinite(data.fps.current)) {
                    title = L"FPS";
                    number = num(data.fps.current);
                } else if (style == Extra) {
                    switch (i) {
                        case GPU:
                            title = L"VRAM";
                            number = gib(data.vram);
                            break;
                        case RAM:
                            number = gib(data.ram);
                            break;
                        case Battery:
                            number = data.power.BatteryLifeTime == DWORD(-1)
                                         ? (data.power.ACLineStatus == 1 ? L"AC" : L"—")
                                         : num(data.power.BatteryLifeTime / 60., 0, L" min");
                            break;
                        case Disk:
                            title = data.disk.drive + L" free";
                            number = data.disk.total > 0 ? gib(data.disk.total - data.disk.used) : L"—";
                            break;
                        case Net:
                            number = data.net.link;
                            break;
                    }
                }
                text(small, title, l, 2, end - l, 16);
                HFONT valueFont = number.size() > 5 ? digits : big;
                text(valueFont, number.empty() ? L"—" : number, l, 15, end - l, 22);
            }
            if (graph) {
                const auto& hist = data.history[i];
                double scale = pair ? 1 : 100;
                if (pair)
                    for (unsigned n = 0; n < hist.count(); ++n) {
                        auto point = hist.at(n);
                        scale = std::max({scale, point.r.value, point.r.other});
                    }
                constexpr Tick span = trendWindow;
                for (int k = 0; k <= (pair ? 1 : 0); ++k) {
                    bool line = false;
                    for (unsigned n = 0; n < hist.count(); ++n) {
                        auto point = hist.at(n);
                        auto age = data.asOf - point.ms;
                        if (age > span)
                            break;
                        double val = k ? point.r.other : point.r.value;
                        if (val < 0) {
                            line = false;
                            continue;
                        }
                        int x = px(r - 5) - int(age * px(36) / span);
                        int base = px(pair ? 19 : 31);
                        int dy = int(std::clamp(val / scale, 0., 1.) * px(pair ? 13 : 24));
                        int y = base + (pair && (i == Net ? k == 0 : k == 1) ? dy : -dy);
                        if (style == Bars) {
                            MoveToEx(dc, x, base, nullptr);
                            LineTo(dc, x, y);
                        } else if (line && hist.connected(n, trendGap(prefs.period(i))))
                            LineTo(dc, x, y);
                        else {
                            MoveToEx(dc, x, y, nullptr);
                            SetPixelV(dc, x, y, RGB(255, 255, 255));
                        }
                        line = true;
                    }
                }
            }
            // Convert the GDI grayscale coverage mask to premultiplied BGRA; alpha 1 keeps gaps clickable.
            GdiFlush();
            bool highlight = hover == i || active == i;
            int edge = px(end), markerEnd = px(l + 17);
            unsigned primaryInk = theme.orange;
            if (pair && i == Net) {
                primaryInk = dark ? 0xff5858 : 0xe03238;
                // Add smooth 6 DIP circles to the coverage mask before tinting each row.
                const double radius = 3.0 * dpi / 96;
                const int cx = px(l + 9), extent = int(ceil(radius));
                for (int cy : {px(10), px(26)})
                    for (int y = cy - extent; y < cy + extent; ++y)
                        for (int x = cx - extent; x < cx + extent; ++x) {
                            double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
                            double coverage = std::clamp(radius + 0.5 - sqrt(dx * dx + dy * dy), 0., 1.);
                            pixels[y * w + x] = unsigned(255 * coverage + 0.5);
                        }
            }
            const bool hasTitle = !pair && !battery && !bluetooth && !sensors && style != Label && style != Symbol;
            const int iconEnd = style == BatteryIcon ? x1 : px(centre);
            const bool lowBattery = battery && v.value >= 0 && v.value <= 20;
            int radius = px(6);
            for (int y = 0; y < h; ++y)
                for (int x = x0; x < x1; ++x) {
                    auto& pixel = pixels[y * w + x];
                    unsigned a = pixel & 255;
                    unsigned ink = theme.text;
                    if (x == x0 && prefs.separator)
                        ink = theme.muted;
                    else if (charging && x < iconEnd)
                        ink = dark ? 0x53df85 : 0x09843f;
                    else if (lowBattery && !charging && x < iconEnd)
                        ink = dark ? 0xff5858 : 0xe03238;
                    else if (pair && (x < markerEnd || (graph && x >= edge)))
                        ink = y < h / 2 ? primaryInk : theme.blue;
                    else if ((graph && x >= edge) || (style == Dial && y > px(14)))
                        ink = theme.blue;
                    else if (hasTitle && y < px(18))
                        ink = dark ? 0xd9d9de : 0x37373a;
                    bool hot = highlight && rounded(x - x0 - 1, y, x1 - x0 - 2, h, radius);
                    bool solid = (floating || print) && rounded(x, y, w, h, radius);
                    unsigned bg = hot ? theme.selected : theme.bg;
                    if (data.paused)
                        ink = theme.muted;
                    if (solid || hot)
                        pixel = 0xff000000 | blend(ink, bg, a);
                    else
                        pixel = (std::max(1u, a) << 24) | blend(ink, 0, a);
                }
        }
    if (print)
        BitBlt(print, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    else {
        POINT origin{};
        SIZE size{w, h};
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd, nullptr, &pos, &size, dc, &origin, 0, &bf, ULW_ALPHA);
    }
    SelectObject(dc, oldFont);
    SelectObject(dc, oldPen);
    SelectObject(dc, original);
    for (HFONT f : {small, big, digits, icon})
        DeleteObject(f);
    DeleteObject(pen);
    DeleteObject(bitmap);
    DeleteDC(dc);
}
} // namespace trayloom
