#include "game_target.h"
#include <dwmapi.h>

namespace trayloom {
namespace {
wstring executableName(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return {};
    wchar_t path[1024]{};
    DWORD size = DWORD(std::size(path));
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!ok)
        return {};
    const auto file = wcsrchr(path, L'\\');
    return file ? file + 1 : path;
}

bool eligible(HWND window, DWORD pid) {
    if (!pid || !IsWindowVisible(window) || IsIconic(window) || window == GetShellWindow())
        return false;
    wchar_t cls[128]{};
    GetClassNameW(window, cls, int(std::size(cls)));
    for (auto skip : {L"WorkerW", L"Progman", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"#32768",
                      L"Chrome_WidgetWin_1", L"MozillaWindowClass"})
        if (!_wcsicmp(cls, skip))
            return false;
    return true;
}
} // namespace

Tick GameTarget::update(FpsData& data, Tick now, bool enabled) {
    if (!enabled) {
        if (due) {
            monitor.sample(0, now);
            data = {};
            target = nullptr;
            pid = 0;
            name.clear();
            due = 0;
        }
        return now + 60000;
    }
    if (now < due)
        return due;

    HWND window = GetForegroundWindow();
    DWORD next = 0;
    GetWindowThreadProcessId(window, &next);
    // Opening our own panel must not change the application being measured.
    if (next == GetCurrentProcessId()) {
        window = target;
        next = 0;
        GetWindowThreadProcessId(window, &next);
    }
    if (!eligible(window, next)) {
        next = 0;
        window = nullptr;
    }
    if (pid != next || target != window) {
        name = next ? executableName(next) : wstring{};
        pid = next;
    }
    target = window;
    // Fullscreen media players can also call Present continuously.
    bool media = false;
    for (auto player : {L"vlc.exe", L"mpv.exe", L"PotPlayerMini64.exe", L"PotPlayerMini.exe", L"wmplayer.exe",
                        L"Microsoft.Media.Player.exe", L"Video.UI.exe"})
        if (!_wcsicmp(name.c_str(), player))
            media = true;
    auto result = monitor.sample(media ? 0 : pid, now);
    if (result.current >= 0 || result.denied) {
        result.name = name;
        data = std::move(result);
    } else if (!data.points.empty() && now <= data.points.back().ms + 60000) {
        // Keep the last trace for inspection, never show it as a live frame rate.
        data.current = data.ms = missing;
    } else {
        data = {};
    }
    due = now + 1000;
    return due;
}

HWND fullscreenTarget(DWORD pid) {
    HWND window = GetForegroundWindow();
    DWORD foreground = 0;
    GetWindowThreadProcessId(window, &foreground);
    if (!pid || foreground != pid || !eligible(window, pid))
        return nullptr;
    MONITORINFO monitor{sizeof(MONITORINFO)};
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor))
        return nullptr;
    RECT rect{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof rect)) &&
        !GetWindowRect(window, &rect))
        return nullptr;
    const auto& bounds = monitor.rcMonitor;
    return rect.left <= bounds.left && rect.right >= bounds.right && rect.top <= bounds.top &&
                   rect.bottom >= bounds.bottom
               ? window
               : nullptr;
}
} // namespace trayloom
