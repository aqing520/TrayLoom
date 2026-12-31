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
    constexpr unsigned background = 0xd0101319;
    unsigned pixel = 0;
    for (int shift : {0, 8, 16, 24}) {
        const auto fg = (ink >> shift) & 255;
        const auto bg = (background >> shift) & 255;
        pixel |= ((fg * coverage + bg * (255 - coverage) + 127) / 255) << shift;
    }
    return pixel;
}

bool render(HWND window, POINT pos, SIZE size, int dpi, const std::array<wstring, 4>& values) {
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
        x += 88;
    }
    GdiFlush();
    int radius = px(9), accentEnd = px(90);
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
    int width = 96;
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
    if (!moved && values == displayed)
        return;
    if (!render(window, pos, size, dpi, values) ||
        (moved &&
         !SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE))) {
        hide();
        return;
    }
    origin = pos;
    lastDpi = dpi;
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
