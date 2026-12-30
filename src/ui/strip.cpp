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
} // namespace
void Strip::draw(POINT pos, HDC print) const {
    auto px = [&](int v) { return MulDiv(v, dpi, 96); };
    const int w = px(layout.width), h = px(barHeight);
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
    HFONT chinese = font(12, L"Microsoft YaHei UI"), icon = font(18, L"Segoe MDL2 Assets");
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
    for (int i : prefs.order)
        if (layout.right[i]) {
            int l = layout.left[i], r = layout.right[i], style = prefs.format[i];
            int inset = (prefs.padding[i] + prefs.gap) / 2;
            int x0 = px(l), x1 = px(r);
            if (prefs.separator && l)
                segment(l, 8, l, 30);
            l += inset;
            r -= inset;
            bool graph = style == Graphic || style == Bars;
            int end = r - (graph ? 43 : 0);
            auto v = data.metrics[i];
            bool pair = (i == Net || i == Disk) && (style == Numeric || graph);
            bool reversed = i == Net && prefs.reverse;
            if (pair) {
                for (int j : {0, 1}) {
                    int mid = j ? 26 : 10;
                    bool down = bool(j) != reversed;
                    double speedValue = down ? v.value : v.other;
                    if (i == Net) {
                        text(digits, rate(speedValue, prefs.bits), l + 19, mid - 9, end - l - 19, 18, DT_LEFT);
                    } else {
                        auto [number, label] = speed(speedValue);
                        text(prefs.english ? digits : chinese, down ? prefs.tr(L"读", L"R") : prefs.tr(L"写", L"W"),
                             l + 4, mid - 9, 20, 18);
                        text(digits, number, end - 72, mid - 9, 30, 18, DT_RIGHT);
                        text(digits, label, end - 38, mid - 9, 36, 18, DT_LEFT);
                    }
                }
            } else if (style == Symbol && i == Battery) {
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                RoundRect(dc, px(l + 4), px(12), px(l + 27), px(26), px(4), px(4));
                segment(l + 28, 16, l + 28, 22);
                int fill = int(17 * std::max(0., v.value) / 100);
                if (fill > 0) {
                    RECT rect{px(l + 7), px(15), px(l + 7 + fill), px(23)};
                    FillRect(dc, &rect, HBRUSH(GetStockObject(WHITE_BRUSH)));
                }
                bool charging = data.power.BatteryFlag != 255 && (data.power.BatteryFlag & 8);
                if (data.power.ACLineStatus == 1)
                    text(charging && !prefs.english ? chinese : small, charging ? prefs.tr(L"充电", L"CHG") : L"AC",
                         l + 29, 2, end - l - 29, 16);
                text(digits, percent(v.value), l + 29, data.power.ACLineStatus == 1 ? 15 : 8, end - l - 29, 22);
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
                if (style == Extra) {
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
                            title = data.disk.drive + prefs.tr(L" 可用", L" free");
                            number = data.disk.total > 0 ? gib(data.disk.total - data.disk.used) : L"—";
                            break;
                        case Net:
                            number = data.net.link;
                            break;
                        case Sensors:
                            title = L"FAN 0";
                            number = num(data.sensors.fan0, 0, L" RPM");
                            break;
                        case Bluetooth:
                            number = num(data.connected, 0, prefs.tr(L" 台", L""));
                            break;
                    }
                } else {
                    if (i == Battery && data.power.ACLineStatus == 1)
                        title = (data.power.BatteryFlag != 255 && (data.power.BatteryFlag & 8)) ? L"BAT +" : L"AC";
                }
                text(i == Disk && style == Extra && !prefs.english ? chinese : small, title, l, 2, end - l, 16);
                bool deviceCount = i == Bluetooth && (style == Extra || v.value < 0);
                HFONT valueFont = deviceCount && !prefs.english ? chinese : number.size() > 5 ? digits : big;
                text(valueFont, number.empty() ? L"—" : number, l, 15, end - l, 22);
            }
            if (graph) {
                const auto& hist = data.history[i];
                double scale = pair ? 1 : 100;
                if (pair)
                    for (unsigned n = 0; n < hist.count; ++n) {
                        auto point = hist.at(n);
                        scale = std::max({scale, point.r.value, point.r.other});
                    }
                Tick span = std::min(60000, prefs.period(i) * 15000);
                for (int k = 0; k <= (pair ? 1 : 0); ++k) {
                    bool line = false;
                    for (unsigned n = 0; n < hist.count; ++n) {
                        auto point = hist.at(n);
                        auto age = hist.at(0).ms - point.ms;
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
                        int y = base + (pair && (bool(k) != reversed) ? -dy : pair ? dy : -dy);
                        if (style == Bars) {
                            MoveToEx(dc, x, base, nullptr);
                            LineTo(dc, x, y);
                        } else if (line && hist.at(n - 1).ms - point.ms <= prefs.period(i) * 1800ULL)
                            LineTo(dc, x, y);
                        else
                            MoveToEx(dc, x, y, nullptr);
                        line = true;
                    }
                }
            }
            // Convert the GDI grayscale coverage mask to premultiplied BGRA; alpha 1 keeps gaps clickable.
            GdiFlush();
            bool highlight = hover == i || active == i;
            int edge = px(end), markerEnd = px(l + (i == Net ? 16 : 24));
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
            bool hasTitle =
                !pair && style != Label && (style != Symbol || (i == Battery && data.power.ACLineStatus == 1));
            int radius = px(6);
            for (int y = 0; y < h; ++y)
                for (int x = x0; x < x1; ++x) {
                    auto& pixel = pixels[y * w + x];
                    unsigned a = pixel & 255;
                    unsigned ink = theme.text;
                    if (x == x0 && prefs.separator)
                        ink = theme.muted;
                    else if (pair && (x < markerEnd || (graph && x >= edge)))
                        ink = ((y < h / 2) != reversed) ? primaryInk : theme.blue;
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
    for (HFONT f : {small, big, digits, chinese, icon})
        DeleteObject(f);
    DeleteObject(pen);
    DeleteObject(bitmap);
    DeleteDC(dc);
}
} // namespace trayloom
