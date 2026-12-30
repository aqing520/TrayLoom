#include "application.h"

namespace trayloom {
void Application::beginUpdate() {
    using update::Status;
    if (pendingUpdate.valid())
        return;
    if (release.status == Status::Available)
        release.status = Status::Downloading;
    else
        release = {Status::Checking};
    try {
        pendingUpdate = std::async(std::launch::async, update::fetch, release);
    } catch (...) {
        release = {Status::Failed};
    }
}

void Application::pollUpdate() {
    using update::Status;
    if (pendingUpdate.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    try {
        release = pendingUpdate.get();
        if (release.status == Status::Ready) {
            auto result = Status::SettingsError;
            if (config.prepareUpdate(p, ui.saved)) {
                ui.saved = true;
                result = update::install(release);
            }
            if (result == Status::Ready) {
                DestroyWindow(bar);
                return;
            }
            release = {result};
        }
    } catch (...) {
        release = {Status::Failed};
    }
    ui.updateStatus = release.status;
    ui.latest = release.tag;
    if (fly)
        InvalidateRect(fly, nullptr, FALSE);
}

bool Application::systemDark() {
    DWORD light = 0, cb = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &cb);
    return !light;
}

void Application::bindKeys() {
    hotkeyError = false;
    for (int i = 0; i <= Count; ++i) {
        UnregisterHotKey(bar, 100 + i);
        if (p.hotkeys &&
            !RegisterHotKey(bar, 100 + i, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, i == Count ? '0' : '1' + i))
            hotkeyError = true;
    }
    ui.hotkeyError = hotkeyError;
}

void Application::notify() {
    auto msg = alerts.evaluate(s, p);
    if (msg.empty() || paused)
        return;
    auto info = tray;
    info.uFlags = NIF_INFO;
    info.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
    wcscpy_s(info.szInfoTitle, appTitle);
    wcsncpy_s(info.szInfo, msg.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &info);
}

void Application::addTray(bool update) {
    tray.cbSize = sizeof(tray);
    tray.hWnd = bar;
    tray.uID = 1;
    tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    tray.uCallbackMessage = trayEvent;
    tray.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wcscpy_s(tray.szTip,
             p.tr(L"TrayLoom · 单击设置，右键菜单", L"TrayLoom · Click for settings, right-click for menu"));
    Shell_NotifyIconW(update ? NIM_MODIFY : NIM_ADD, &tray);
}

int Application::run(HINSTANCE h) {
    instance = h;
    WNDCLASSW wc{};
    wc.hInstance = h;
    wc.lpfnWndProc = dispatch;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(h, MAKEINTRESOURCEW(1));
    for (auto cls : {barClass, panelClass, dockClass}) {
        wc.lpszClassName = cls;
        if (!RegisterClassW(&wc))
            return 1;
    }
    bar = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_LAYERED, barClass, appTitle,
                          WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, h, this);
    if (!bar)
        return 1;
    addTray();
    bindKeys();
    worker.start(bar, {p, Closed, false});
    SetTimer(bar, 1, 1000, nullptr);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
} // namespace trayloom
