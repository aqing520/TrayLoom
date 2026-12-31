#include "game_overlay.h"
#include <trayloom/format.h>

namespace trayloom {
namespace {
constexpr wchar_t overlayClass[] = L"TrayLoom.GameOverlay";

LRESULT CALLBACK overlayProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST)
        return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    if (msg == WM_CLOSE)
        return 0;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND createOverlay(const RECT& monitor) {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = overlayProc;
    wc.lpszClassName = overlayClass;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return nullptr;
    constexpr DWORD style = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    return CreateWindowExW(style, overlayClass, L"TrayLoom · FPS", WS_POPUP, monitor.left, monitor.top, 1, 1, nullptr,
                           nullptr, wc.hInstance, nullptr);
}

// White GDI text is a coverage mask. Keep the text opaque over a translucent charcoal background.
unsigned shade(unsigned coverage, unsigned ink) {
    constexpr unsigned background = 0x73090b0e; // Premultiplied ARGB, 45% opacity.
    unsigned pixel = 0;
    for (int shift : {0, 8, 16, 24}) {
        const auto fg = (ink >> shift) & 255;
        const auto bg = (background >> shift) & 255;
        pixel |= ((fg * coverage + bg * (255 - coverage) + 127) / 255) << shift;
    }
    return pixel;
}

constexpr int chartWidth = 88;
constexpr Tick chartSpan = trendWindow;

// Draw into the same coverage mask as the labels. The newest sample stays on the right.
void sparkline(unsigned* pixels, SIZE size, int dpi, const std::vector<Point>& points) {
    if (points.empty())
        return;
    const Tick now = points.back().ms;
    auto valid = [now](const Point& p) {
        return p.ms <= now && now - p.ms <= chartSpan && p.r.value >= 0 && std::isfinite(p.r.value);
    };
    double high = 0, low = INFINITY;
    for (const auto& p : points) {
        if (valid(p)) {
            high = std::max(high, p.r.value);
            low = std::min(low, p.r.value);
        }
    }
    if (low > high)
        return;
    // A minimum range keeps sub-frame jitter from looking like a large drop.
    const double range = std::max({10., high * .3, high - low});
    const double bottom = std::max(0., (high + low - range) / 2);
    const double scale = dpi / 96.;
    auto stroke = [&](double x0, double y0, double x1, double y1, double radius) {
        const double dx = x1 - x0, dy = y1 - y0, length2 = dx * dx + dy * dy;
        const int left = std::max(0, int(x0 - radius - 1));
        const int top = std::max(0, int(std::min(y0, y1) - radius - 1));
        const int right = std::min(int(size.cx), int(x1 + radius + 2));
        const int end = std::min(int(size.cy), int(std::max(y0, y1) + radius + 2));
        for (int y = top; y < end; ++y)
            for (int x = left; x < right; ++x) {
                const double u = x + .5 - x0, v = y + .5 - y0;
                const double t = length2 ? std::clamp((u * dx + v * dy) / length2, 0., 1.) : 0.;
                const double a = u - t * dx, b = v - t * dy;
                const double alpha = std::clamp(radius + .5 - std::sqrt(a * a + b * b), 0., 1.);
                auto& pixel = pixels[y * size.cx + x];
                pixel = std::max(pixel, unsigned(alpha * 255 + .5));
            }
    };
    const Point* previous = nullptr;
    double px = 0, py = 0;
    for (const auto& p : points) {
        if (!valid(p)) {
            previous = nullptr;
            continue;
        }
        const double x = scale * (94 + (chartWidth - 12) * (1. - double(now - p.ms) / chartSpan));
        const double y = scale * (27 - 18 * (p.r.value - bottom) / range);
        if (previous && p.ms - previous->ms <= trendGap(1))
            stroke(px, py, x, y, .8 * scale);
        else
            stroke(x, y, x, y, .8 * scale);
        if (&p == &points.back())
            stroke(x, y, x, y, 2 * scale);
        previous = &p;
        px = x;
        py = y;
    }
}

bool render(HWND window, POINT pos, SIZE size, int dpi, const std::array<wstring, 4>& values,
            const std::vector<Point>& points) {
    auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return false;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), size.cx, -size.cy, 1, 32, BI_RGB};
    unsigned* pixels = nullptr;
    auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
    if (!bitmap) {
        DeleteDC(dc);
        return false;
    }
    auto oldBitmap = SelectObject(dc, bitmap);
    memset(pixels, 0, size_t(size.cx) * size.cy * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    auto font = [&](int height) {
        return CreateFontW(-px(height), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    };
    auto label = font(12), number = font(15);
    auto oldFont = SelectObject(dc, label);
    constexpr const wchar_t* titles[] = {L"FPS", L"CPU", L"GPU", L"RAM"};
    int x = 12;
    for (size_t i = 0; i < values.size(); ++i) {
        if (values[i].empty())
            continue;
        RECT name{px(x), 0, px(x + 30), size.cy};
        RECT value{px(x + 31), 0, px(x + 72), size.cy};
        SelectObject(dc, label);
        DrawTextW(dc, titles[i], -1, &name, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(dc, number);
        DrawTextW(dc, values[i].c_str(), -1, &value, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        x += 88 + (i == 0 ? chartWidth : 0);
    }
    GdiFlush();
    sparkline(pixels, size, dpi, points);
    int radius = px(9), accentEnd = px(90 + chartWidth);
    for (int y = 0; y < size.cy; ++y) {
        const int dy = std::max(0, radius - std::min(y, int(size.cy) - 1 - y));
        for (int col = 0; col < size.cx; ++col) {
            auto& pixel = pixels[y * size.cx + col];
            const int dx = std::max(0, radius - std::min(col, int(size.cx) - 1 - col));
            if (dx * dx + dy * dy > radius * radius)
                pixel = 0;
            else
                pixel = shade(pixel & 255, col < accentEnd ? 0xff7df3b2 : 0xfff2f5fb);
        }
    }
    POINT source{};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    bool ok = UpdateLayeredWindow(window, nullptr, &pos, &size, dc, &source, 0, &blend, ULW_ALPHA) != FALSE;
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBitmap);
    DeleteObject(label);
    DeleteObject(number);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return ok;
}
} // namespace

void GameOverlay::show(HWND target, const Snapshot& s, const Prefs& p) {
    MONITORINFO info{sizeof(MONITORINFO)};
    const auto monitor = MonitorFromWindow(target, MONITOR_DEFAULTTONULL);
    if (!target || p.overlay < 1 || p.overlay > 4 || !monitor || !GetMonitorInfoW(monitor, &info)) {
        hide();
        return;
    }
    // Query our per-monitor-aware window's DPI even when the game itself is DPI-unaware.
    if (window && MonitorFromWindow(window, MONITOR_DEFAULTTONULL) != monitor)
        hide();
    const RECT& bounds = info.rcMonitor;
    if (!window)
        window = createOverlay(bounds);
    if (!window)
        return;
    int dpi = int(GetDpiForWindow(window));
    if (!dpi)
        dpi = 96;
    std::array<wstring, 4> values{};
    values[0] = num(s.fps.denied ? missing : s.fps.current);
    int width = 96 + chartWidth;
    for (auto module : {CPU, GPU, RAM})
        if (p.enabled(module) && s.metrics[module].value >= 0) {
            values[1 + module] = percent(s.metrics[module].value);
            width += 88;
        }
    SIZE size{MulDiv(width, dpi, 96), MulDiv(36, dpi, 96)};
    const int gap = MulDiv(16, dpi, 96);
    const bool right = p.overlay == 2 || p.overlay == 4;
    POINT pos{right ? bounds.right - gap - size.cx : bounds.left + gap,
              p.overlay >= 3 ? bounds.bottom - gap - size.cy : bounds.top + gap};
    const bool moved = game != target || pos.x != origin.x || pos.y != origin.y || dpi != lastDpi;
    const Tick sample = s.fps.points.empty() ? 0 : s.fps.points.back().ms;
    if (!moved && values == displayed && sample == lastSample)
        return;
    if (!render(window, pos, size, dpi, values, s.fps.points) ||
        (moved &&
         !SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE))) {
        hide();
        return;
    }
    origin = pos;
    lastDpi = dpi;
    lastSample = sample;
    game = target;
    displayed = std::move(values);
}

void GameOverlay::hide() {
    if (window) {
        DestroyWindow(window);
        window = nullptr;
        game = nullptr;
    }
}
} // namespace trayloom
