#include "application.h"
#include "monitors/game_target.h"
#include <dwmapi.h>

namespace trayloom {
namespace {
bool fullScreen() {
    HWND fg = GetForegroundWindow();
    if (!fg || !IsWindowVisible(fg) || fg == GetShellWindow())
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId())
        return false;
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) && !GetWindowRect(fg, &r))
        return false;
    if (r.left > 0 || r.top > 0 || r.right < GetSystemMetrics(SM_CXSCREEN) || r.bottom < GetSystemMetrics(SM_CYSCREEN))
        return false;
    wchar_t name[128]{};
    GetClassNameW(fg, name, 128);
    return wcscmp(name, L"WorkerW") && wcscmp(name, L"Progman") && wcscmp(name, L"Shell_TrayWnd");
}
RECT workArea() {
    RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    return work;
}
} // namespace

void Application::detach() {
    if (docked && GetWindowThreadProcessId(docked, nullptr) == GetCurrentThreadId())
        DestroyWindow(docked);
    docked = host = nullptr;
}

bool Application::attach(HWND shell) {
    if (docked && host == shell && IsWindow(docked))
        return true;
    detach();
    docked = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY, dockClass, appTitle, WS_CHILD, 0,
                             0, 1, 1, shell, nullptr, instance, this);
    if (!docked)
        return false;
    host = shell;
    ShowWindow(bar, SW_HIDE);
    return true;
}

void Application::drawBar(HDC print) {
    POINT origin = pos;
    if (docked)
        ScreenToClient(host, &origin);
    Strip{stripWindow(), p, s, layout(), dpi, floating ? dark() : osDark, floating, hover, ui.page}.draw(origin, print);
}

void Application::positionPanel() {
    if (!fly)
        return;
    auto work = workArea();
    ui.fit(cache.display(ui.page, p, s));
    int h = ui.height(p);
    int gap = px(8);
    int available = work.bottom - work.top - gap * 2;
    if (floating && !hidden && IsWindowVisible(stripWindow()))
        available = pos.y - work.top - gap * 2;
    int height = std::max(1, std::min(px(h), available));
    flyWidth = MulDiv(panelWidth, height, h);
    auto dims = layout();
    int center = work.left + flyWidth / 2 + gap, y = work.bottom - gap - height;
    if (!hidden && IsWindowVisible(stripWindow())) {
        if (ui.page != Settings && anchor < Count && dims.right[anchor])
            center = pos.x + px((dims.left[anchor] + dims.right[anchor]) / 2);
        y = pos.y <= work.top ? work.top + gap : pos.y - height - gap;
    }
    int x = std::clamp(center - flyWidth / 2, int(work.left) + gap,
                       std::max(int(work.left) + gap, int(work.right) - flyWidth - gap));
    RECT old{}, next{x, y, x + flyWidth, y + height};
    GetWindowRect(fly, &old);
    if (!EqualRect(&old, &next))
        SetWindowPos(fly, HWND_TOPMOST, x, y, flyWidth, height, SWP_NOACTIVATE);
}

void Application::position(bool paint) {
    HWND game = nullptr;
    if (!paused && !hidden && p.trackFps() && p.overlay && s.fps.current > 0 && !s.fps.denied)
        game = fullscreenTarget(s.fps.pid);
    if (game)
        overlay.show(game, s, p);
    else
        overlay.hide();
    if (hidden || !layout().width || fullScreen()) {
        if (IsWindowVisible(stripWindow()))
            ShowWindow(stripWindow(), SW_HIDE);
        positionPanel();
        return;
    }
    auto work = workArea();
    HWND shell = FindWindowW(L"Shell_TrayWnd", nullptr);
    dpi = int(GetDpiForWindow(shell ? shell : bar));
    if (dpi <= 0)
        dpi = 96;
    int w = px(layout().width), h = px(barHeight);
    const auto& b = task.bounds;
    int x = -1;
    RECT current{};
    if (!p.floating && shell && task.shell == shell && !task.unavailable && GetWindowRect(shell, &current) &&
        EqualRect(&current, &b) && b.bottom - b.top >= h)
        x = gapX(b, task.busy, w, px(6));
    if (x >= 0 && !attach(shell))
        x = -1;
    if (x < 0)
        detach();
    bool dock = x >= 0;
    POINT next{x < 0 ? work.left + px(6) : x, x < 0 ? work.bottom - h - px(8) : b.top + (b.bottom - b.top - h) / 2};
    if (x < 0) {
        RECT old{}, overlap{}, dest{next.x, next.y, next.x + w, next.y + h};
        auto other = FindWindowW(nullptr, L"Pulse · 任务栏");
        if (other && IsWindowVisible(other) && GetWindowRect(other, &old) && IntersectRect(&overlap, &old, &dest))
            next.y = old.top - h - px(5);
    }
    bool moved = pos.x != next.x || pos.y != next.y || !IsWindowVisible(stripWindow()) || floating == dock;
    floating = !dock;
    pos = next;
    if (paint || moved)
        drawBar();
    if (moved)
        SetWindowPos(stripWindow(), docked ? HWND_TOP : HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    positionPanel();
}

void Application::close() {
    if (!fly)
        return;
    HWND old = fly;
    fly = nullptr;
    dismissedOption = None;
    bool saved = ui.saved;
    ui = PanelState{};
    ui.saved = saved;
    anchor = Closed;
    DestroyWindow(old);
    // Reuse drawing resources across quick reopens. Detail sampling still follows panel visibility.
    releasePanelAt = GetTickCount64() + 2000;
    if (IsWindowVisible(stripWindow()))
        drawBar();
    request();
}

void Application::open(Module page, bool toggle) {
    if (page == ui.page && toggle) {
        close();
        return;
    }
    if (page != Settings)
        anchor = page;
    ui.selectedProcess = ui.pressedProcess = {};
    ui.pressedRow = None;
    ui.more = 0;
    ui.alternate = false;
    ui.paused = paused;
    ui.hotkeyError = hotkeyError;
    if (page == Settings)
        ui.tab = 0;
    ui.error.clear();
    ++visit;
    ui.page = page;
    ui.cursor = -1;
    ui.focus = None;
    ui.hover = None;
    ui.controls.clear();
    if (!fly) {
        fly = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, panelClass, panelTitle(), WS_POPUP, 0, 0, 1, 1, nullptr,
                              nullptr, instance, this);
        if (!fly) {
            ui.page = Closed;
            return;
        }
        DWORD round = DWMWCP_ROUND;
        DwmSetWindowAttribute(fly, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof(round));
    }
    releasePanelAt = 0;
    BOOL isDark = dark();
    DwmSetWindowAttribute(fly, DWMWA_USE_IMMERSIVE_DARK_MODE, &isDark, sizeof(isDark));
    positionPanel();
    ShowWindow(fly, SW_SHOW);
    SetForegroundWindow(fly);
    InvalidateRect(fly, nullptr, FALSE);
    if (IsWindowVisible(stripWindow()))
        drawBar();
    request();
}
} // namespace trayloom
