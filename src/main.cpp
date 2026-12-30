#include "core/worker.h"
#include "monitors/gpu.h"
#include "ui/selection.h"
#include "core/config.h"
#include "core/alerts.h"
#include <windowsx.h>
#include <objbase.h>
#include <shellapi.h>
#include <dwmapi.h>

namespace trayloom {
namespace {
constexpr UINT trayEvent = WM_APP + 2;
constexpr UINT ShowSettings = 101, Hide = 102, Quit = 103, ShowAll = 104, Suspend = 105, ShowModule = 110;
constexpr wchar_t barClass[] = L"TrayLoom.Strip", panelClass[] = L"TrayLoom.Panel";
constexpr wchar_t appTitle[] = L"TrayLoom";
constexpr int seconds[] = {1, 2, 5};
bool systemDark() {
    DWORD light = 0, cb = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &cb);
    return !light;
}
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
void trackMouse(HWND hwnd) {
    TRACKMOUSEEVENT ev{sizeof(ev), TME_LEAVE, hwnd, 0};
    TrackMouseEvent(&ev);
}
struct App {
    Config config;
    Prefs p = config.load();
    // The top-level window owns the tray icon, hotkeys and worker messages even when
    // Explorer destroys the child during a taskbar restart.
    HWND bar{}, docked{}, host{}, fly{};
    HINSTANCE instance{};
    UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    NOTIFYICONDATAW tray{};
    bool hidden = false, floating = true, osDark = systemDark(), menuOpen = false;
    int dpi = 96, flyWidth = panelWidth;
    POINT pos{};
    Module hover = Closed, anchor = Closed;
    Snapshot s;
    Taskbar task;
    Panel panel;
    PanelState ui;
    const Selection* activeOptions = nullptr;
    bool menuShaped = false;
    Worker worker;
    Alerts alerts;
    bool paused = false, hotkeyError = false;
    DetailCache cache;
    unsigned visit = 0;
    void bindKeys() {
        hotkeyError = false;
        for (int i = 0; i <= Count; ++i) {
            UnregisterHotKey(bar, 100 + i);
            if (p.hotkeys &&
                !RegisterHotKey(bar, 100 + i, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, i == Count ? '0' : '1' + i))
                hotkeyError = true;
        }
        ui.hotkeyError = hotkeyError;
    }
    void notify() {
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

    bool dark() const { return p.theme ? p.theme == 2 : osDark; }
    Layout layout() const { return Layout(p, s.metrics[Battery].value == 100); }
    int px(int dip) const { return MulDiv(dip, dpi, 96); }
    void request() { worker.update({p, ui.page, hidden, paused, ui.alternate, ui.range, visit}); }
    const wchar_t* panelTitle() const { return p.tr(L"TrayLoom · 详情", L"TrayLoom · Details"); }
    void addTray(bool update = false) {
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
    HWND stripWindow() const { return docked ? docked : bar; }
    void detach() {
        if (docked && GetWindowThreadProcessId(docked, nullptr) == GetCurrentThreadId())
            DestroyWindow(docked);
        docked = host = nullptr;
    }
    bool attach(HWND shell) {
        if (docked && host == shell && IsWindow(docked))
            return true;
        detach();
        docked = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY, dockClass, appTitle, WS_CHILD,
                                 0, 0, 1, 1, shell, nullptr, instance, this);
        if (!docked)
            return false;
        host = shell;
        ShowWindow(bar, SW_HIDE);
        return true;
    }
    void drawBar(HDC print = nullptr) {
        POINT origin = pos;
        if (docked)
            ScreenToClient(host, &origin);
        Strip{stripWindow(), p, s, layout(), dpi, floating ? dark() : osDark, floating, hover, ui.page}.draw(origin,
                                                                                                             print);
    }
    void positionPanel() {
        if (!fly)
            return;
        auto work = workArea();
        if (ui.page == Net && !ui.table) {
            const auto& net = cache.display(Net, p, s).net;
            ui.compactNet = !net.wireless || (net.localReady && net.wifi.quality < 0);
        }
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
    void position(bool paint) {
        if (hidden || fullScreen()) {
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
    void close() {
        if (!fly)
            return;
        HWND old = fly;
        fly = nullptr;
        ui = PanelState{};
        anchor = Closed;
        DestroyWindow(old);
        panel.release();
        if (IsWindowVisible(stripWindow()))
            drawBar();
        request();
    }
    void open(Module page, bool toggle = false) {
        if (page == ui.page && toggle) {
            close();
            return;
        }
        if (page != Settings)
            anchor = page;
        ui.more = 0;
        ui.showIPv6 = false;
        ui.alternate = false;
        ui.paused = paused;
        ui.hotkeyError = hotkeyError;
        if (page == Settings) {
            ui.startup = config.startup();
            ui.tab = 0;
        }
        ui.error.clear();
        ++visit;
        ui.page = page;
        ui.table = false;
        ui.cursor = -1;
        ui.focus = None;
        ui.hover = None;
        ui.controls.clear();
        if (!fly) {
            fly = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, panelClass, panelTitle(), WS_POPUP, 0, 0, 1, 1,
                                  nullptr, nullptr, instance, this);
            if (!fly) {
                ui.page = Closed;
                return;
            }
            DWORD round = DWMWCP_ROUND;
            DwmSetWindowAttribute(fly, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof(round));
        }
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
    void shapeMenu(HWND popup) const {
        // The native menu frame can stay white even with a dark owner-drawn client.
        RECT bounds{}, client{};
        POINT origin{};
        if (GetWindowThreadProcessId(popup, nullptr) != GetCurrentThreadId() || !GetWindowRect(popup, &bounds) ||
            !GetClientRect(popup, &client) || !ClientToScreen(popup, &origin))
            return;
        int x = origin.x - bounds.left, y = origin.y - bounds.top;
        HRGN shape = CreateRoundRectRgn(x, y, x + client.right + 1, y + client.bottom + 1, px(14), px(14));
        if (shape && !SetWindowRgn(popup, shape, TRUE))
            DeleteObject(shape);
    }
    int choose(int id, Selection options) {
        auto it = std::find_if(ui.controls.begin(), ui.controls.end(), [id](auto& c) { return c.action == id; });
        if (it == ui.controls.end() || menuOpen)
            return -1;
        RECT bounds{};
        if (!GetWindowRect(fly, &bounds))
            return -1;
        int x = bounds.left + MulDiv(it->box.right, flyWidth, panelWidth);
        int y = bounds.top + MulDiv(it->box.bottom, flyWidth, panelWidth);
        HMENU popup = CreatePopupMenu();
        if (!popup)
            return -1;
        const auto bg = Theme(dark()).popup;
        HBRUSH background = CreateSolidBrush(RGB(bg >> 16, bg >> 8, bg));
        MENUINFO info{sizeof(info)};
        info.fMask = MIM_BACKGROUND;
        info.hbrBack = background;
        if (background)
            SetMenuInfo(popup, &info);
        // Keep the native item strings available to accessibility clients.
        UINT command = 0;
        for (auto& [value, label] : options.items) {
            for (auto& ch : label)
                if (ch < L' ')
                    ch = L' ';
            MENUITEMINFOW item{sizeof(item)};
            item.fMask = MIIM_ID | MIIM_FTYPE | MIIM_STRING | MIIM_STATE;
            item.fType = MFT_OWNERDRAW;
            item.fState = value == options.current ? MFS_CHECKED : MFS_UNCHECKED;
            item.wID = ++command;
            item.dwTypeData = label.data();
            InsertMenuItemW(popup, command - 1, TRUE, &item);
        }
        activeOptions = &options;
        menuShaped = false;
        auto original = fly;
        auto generation = visit;
        menuOpen = true;
        UINT result = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_NONOTIFY, x, y, 0, fly, nullptr);
        menuOpen = false;
        activeOptions = nullptr;
        DestroyMenu(popup);
        if (background)
            DeleteObject(background);
        if (!result || result > options.items.size() || original != fly || generation != visit)
            return -1;
        int value = options.items[result - 1].first;
        return value == options.current ? -1 : value;
    }
    void action(int id) {
        if (id == None || id == Chart)
            return;
        if (id == Close) {
            close();
            return;
        }
        if (id == Gear) {
            open(Settings);
            return;
        }
        if (id == Back && !ui.table) {
            if (anchor == Closed)
                close();
            else
                open(anchor);
            return;
        }
        int value = -1;
        auto options = selectionFor(id, p, ui, cache.display(ui.page, p, s));
        if (!options.items.empty()) {
            value = choose(id, std::move(options));
            if (value < 0)
                return;
        }
        Prefs old = p;
        if (id == LanguageZh || id == LanguageEn) {
            p.english = id == LanguageEn;
            ui.error.clear();
            SetWindowTextW(fly, panelTitle());
            addTray(true);
        }
        if (id == Pin)
            ui.pinned = !ui.pinned;
        if (id == Table || id == Back) {
            ui.table = !ui.table;
            ui.tablePage = 0;
            ui.focus = None;
            ui.hover = None;
            ui.cursor = -1;
        }
        if (id == Previous)
            --ui.tablePage;
        if (id == Next)
            ++ui.tablePage;
        if (id == ToDashboard) {
            open(Dashboard);
            return;
        }
        if (id >= Visit && id < Visit + int(Count)) {
            open(Module(id - Visit));
            return;
        }
        if (id == Range) {
            ui.range = value;
            ui.cursor = -1;
            request();
        }
        if (id == More && value >= 0)
            ui.more = value;
        if (id == Advanced && ui.page == Net && !ui.table) {
            ui.showIPv6 = !ui.showIPv6;
            ui.more = 0;
            positionPanel();
        }
        if (id == Alternate) {
            ui.alternate = !ui.alternate;
            ui.cursor = -1;
            request();
        }
        if (id == SaveMinutes)
            p.archive = !p.archive;
        if (id == Pause) {
            paused = !paused;
            ui.paused = paused;
            request();
        }
        if (id == EnergySettings && ui.page == Battery) {
            ShellExecuteW(fly, L"open", L"ms-settings:batterysaver-usagedetails", nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
        if (id == Device) {
            if (ui.page == GPU)
                p.graphics = value;
            if (ui.page == Net) {
                p.adapter = value;
                ui.more = 0;
            }
            if (ui.page == Disk)
                p.volume = value;
        }
        if (id == LaunchDrive && p.volume == s.volume && s.disk.drive.size() >= 2 && s.disk.drive[0] >= L'A' &&
            s.disk.drive[0] <= L'Z' && s.disk.total > 0) {
            auto path = s.disk.drive.substr(0, 1) + L":\\";
            ShellExecuteW(fly, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        if (id >= Tab && id < Tab + 4) {
            ui.tab = id - Tab;
            ui.focus = None;
            ui.hover = None;
            ui.error.clear();
        }
        for (int i = 0; i < Count; ++i) {
            if (id == Toggle + i)
                p.toggle(i);
            if (id == Style + i)
                p.format[i] = value;
            if (id == Period + i)
                p.intervals[i] = value;
            if (id == Padding + i)
                p.padding[i] = value;
            if (id == Up + i && i > 0)
                std::swap(p.order[i], p.order[i - 1]);
            if (id == Down + i && i + 1 < Count)
                std::swap(p.order[i], p.order[i + 1]);
            if (id == Alert + i)
                p.alerts[i] = value;
        }
        if (id == HighBattery)
            p.highBattery = value;
        if (id == CpuSensor)
            p.cpuTemp = !p.cpuTemp;
        if (id == GpuSensor)
            p.gpuTemp = !p.gpuTemp;
        if (id == Float)
            p.floating = !p.floating;
        if (id == Join)
            p.combined = !p.combined;
        if (id == Gap)
            p.gap = value;
        if (id == Separator)
            p.separator = !p.separator;
        if (id == Rows)
            p.rows = value;
        if (id == RankInterval)
            p.rankSeconds = value;
        if (id == Merge)
            p.merge = !p.merge;
        if (id == Cores)
            p.cores = !p.cores;
        if (id == Units)
            p.bits = value != 0;
        if (id == Reverse)
            p.reverse = !p.reverse;
        if (id == Probe)
            p.probe = !p.probe;
        if (id == PublicIp)
            p.publicIp = value;
        if (id == Fahrenheit)
            p.fahrenheit = value != 0;
        if (id == HideFull)
            p.hideFull = !p.hideFull;
        if (id == Hotkeys) {
            p.hotkeys = !p.hotkeys;
            bindKeys();
        }
        if (id == Startup) {
            ui.error = config.setStartup(!ui.startup)
                           ? L""
                           : p.tr(L"未能更改启动项，请检查权限或同名启动项", L"Cannot update the startup entry");
            ui.startup = config.startup();
        }
        if (id >= ThemeChoice && id < Interval)
            p.theme = id - ThemeChoice;
        if (id >= Interval && id < Interval + 3)
            p.seconds = seconds[id - Interval];
        if (p != old) {
            if (ui.page < Count)
                ++visit;
            cache.invalidate(old, p);
            ui.saved = config.save(p);
            BOOL isDark = dark();
            DwmSetWindowAttribute(fly, DWMWA_USE_IMMERSIVE_DARK_MODE, &isDark, sizeof(isDark));
            request();
            position(true);
        }
        if (fly)
            InvalidateRect(fly, nullptr, FALSE);
    }
    void command(UINT cmd) {
        if (cmd == Quit) {
            DestroyWindow(bar);
            return;
        }
        if (cmd == ShowSettings)
            open(Settings);
        if (cmd == ShowAll)
            open(Dashboard);
        if (cmd == Suspend)
            action(Pause);
        if (cmd >= ShowModule && cmd < ShowModule + Count)
            open(Module(cmd - ShowModule));
        if (cmd == Hide) {
            hidden = !hidden;
            request();
            position(true);
        }
    }
    void menu(HWND owner) {
        menuOpen = true;
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, ShowAll, p.tr(L"系统概览", L"Overview"));
        AppendMenuW(menu, MF_STRING, ShowSettings, p.tr(L"设置…", L"Settings…"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < Count; ++i)
            AppendMenuW(menu, MF_STRING, ShowModule + i, p.name(i));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, Suspend, paused ? p.tr(L"继续采样", L"Resume") : p.tr(L"暂停采样", L"Pause"));
        AppendMenuW(menu, MF_STRING, Hide,
                    hidden ? p.tr(L"显示监控条", L"Show strip") : p.tr(L"隐藏监控条", L"Hide strip"));
        AppendMenuW(menu, MF_STRING, Quit, p.tr(L"退出 TrayLoom", L"Quit TrayLoom"));
        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(owner);
        UINT id =
            TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, owner, nullptr);
        DestroyMenu(menu);
        PostMessageW(owner, WM_NULL, 0, 0);
        menuOpen = false;
        command(id);
    }
    void key(UINT key) {
        if (key == VK_ESCAPE) {
            close();
            return;
        }
        if (key == VK_TAB && !ui.controls.empty()) {
            int n = int(ui.controls.size()), i = 0;
            while (i < n && ui.controls[i].action != ui.focus)
                ++i;
            bool reverse = GetKeyState(VK_SHIFT) < 0;
            int next = (i == n ? (reverse ? n - 1 : 0) : (i + n + (reverse ? -1 : 1)) % n);
            ui.focus = ui.controls[next].action;
        } else if (key == VK_RETURN || key == VK_SPACE) {
            action(ui.focus);
            return;
        } else if ((key == VK_LEFT || key == VK_RIGHT) && ui.page < Count) {
            if (ui.table)
                action(key == VK_LEFT ? Previous : Next);
            else
                ui.cursor =
                    std::clamp((ui.cursor < 0 ? 307 : ui.cursor) + (key == VK_LEFT ? -1 : 1) * 5 * p.seconds, 15, 307);
        } else
            return;
        InvalidateRect(fly, nullptr, FALSE);
    }
    LRESULT message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        const bool strip = hwnd == bar || hwnd == docked;
        if (hwnd == bar && msg == taskbarCreated) {
            addTray();
            task = {};
            position(true);
            return 0;
        }
        switch (msg) {
            case WM_ENTERIDLE:
                if (hwnd == fly && activeOptions && wp == MSGF_MENU && lp && !menuShaped) {
                    menuShaped = true;
                    shapeMenu(HWND(lp));
                }
                break;
            case WM_MEASUREITEM: {
                auto& item = *reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
                if (hwnd == fly && activeOptions && item.CtlType == ODT_MENU && item.itemID &&
                    item.itemID <= activeOptions->items.size()) {
                    panel.measureOption(item, activeOptions->items[item.itemID - 1].second, dpi);
                    return TRUE;
                }
                break;
            }
            case WM_DRAWITEM: {
                auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(lp);
                if (hwnd == fly && activeOptions && item.CtlType == ODT_MENU && item.itemID &&
                    item.itemID <= activeOptions->items.size())
                    return panel.drawOption(item, activeOptions->items[item.itemID - 1].second, dpi, dark(),
                                            item.itemID == activeOptions->items.size());
                break;
            }
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                auto dc = BeginPaint(hwnd, &ps);
                if (hwnd == fly && ui.page != Closed)
                    panel.draw(hwnd, dc, ui, p, s, cache, visit, dark());
                EndPaint(hwnd, &ps);
                return 0;
            }
            case WM_PRINTCLIENT:
                if (strip)
                    drawBar(HDC(wp));
                else if (hwnd == fly)
                    panel.draw(hwnd, HDC(wp), ui, p, s, cache, visit, dark());
                return 0;
            case WM_TIMER:
                position(false);
                return 0;
            case updated:
                worker.read(s, task);
                cache.update(s, visit);
                notify();
                position(true);
                if (fly)
                    InvalidateRect(fly, nullptr, FALSE);
                return 0;
            case WM_SETTINGCHANGE:
            case WM_THEMECHANGED:
            case WM_DISPLAYCHANGE:
            case WM_DPICHANGED:
                if (hwnd == bar) {
                    osDark = systemDark();
                    position(true);
                    if (fly)
                        InvalidateRect(fly, nullptr, FALSE);
                }
                return 0;
            case WM_MOUSEACTIVATE:
                if (strip)
                    return MA_NOACTIVATE;
                break;
            case WM_MOUSEMOVE:
            case WM_LBUTTONUP: {
                bool click = msg == WM_LBUTTONUP;
                if (!click)
                    trackMouse(hwnd);
                if (strip) {
                    Module m = layout().hit(MulDiv(GET_X_LPARAM(lp), 96, dpi));
                    if (click && m < Count)
                        open(p.combined && !(wp & MK_SHIFT) ? Dashboard : m, true);
                    else if (hover != m) {
                        hover = m;
                        drawBar();
                    }
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                } else if (hwnd == fly) {
                    POINT pt{MulDiv(GET_X_LPARAM(lp), panelWidth, flyWidth),
                             MulDiv(GET_Y_LPARAM(lp), panelWidth, flyWidth)};
                    int id = ui.hit(pt);
                    if (click) {
                        ui.focus = None;
                        action(id);
                    } else {
                        int cursor = id == Chart ? pt.x : -1;
                        if (id != ui.hover || cursor != ui.cursor) {
                            ui.hover = id;
                            ui.cursor = cursor;
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        SetCursor(LoadCursorW(nullptr, id == Chart ? IDC_CROSS : id ? IDC_HAND : IDC_ARROW));
                    }
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                if (strip) {
                    hover = Closed;
                    if (IsWindowVisible(stripWindow()))
                        drawBar();
                } else if (hwnd == fly) {
                    ui.hover = None;
                    ui.cursor = -1;
                    InvalidateRect(fly, nullptr, FALSE);
                }
                return 0;
            case WM_RBUTTONUP:
                menu(strip ? bar : hwnd);
                return 0;
            case trayEvent:
                if (lp == WM_LBUTTONUP || lp == NIN_KEYSELECT)
                    open(Settings);
                else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU)
                    menu(bar);
                return 0;
            case WM_HOTKEY:
                if (strip && wp >= 100 && wp <= 100 + Count)
                    open(wp == 100 + Count ? Dashboard : Module(wp - 100), true);
                return 0;
            case WM_COMMAND:
                if (strip)
                    command(LOWORD(wp));
                return 0;
            case WM_KEYDOWN:
                if (hwnd == fly)
                    key(UINT(wp));
                return 0;
            case WM_ACTIVATE:
                if (hwnd == fly && LOWORD(wp) == WA_INACTIVE && !ui.pinned && !menuOpen)
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                break;
            case WM_CLOSE:
                if (hwnd == fly)
                    close();
                else
                    DestroyWindow(hwnd);
                return 0;
            case WM_DESTROY:
                if (hwnd == docked) {
                    docked = host = nullptr;
                    hover = Closed;
                } else if (hwnd == bar) {
                    detach();
                    KillTimer(bar, 1);
                    Shell_NotifyIconW(NIM_DELETE, &tray);
                    if (fly)
                        DestroyWindow(fly);
                    PostQuitMessage(0);
                }
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    static LRESULT CALLBACK dispatch(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE)
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        return app ? app->message(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    }
    int run(HINSTANCE h) {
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
};
} // namespace
} // namespace trayloom
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) {
    if (args && !wcscmp(args, L"--gpu-detail"))
        return trayloom::gpuHost();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\TrayLoom.Strip.1");
    if (!mutex)
        return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (auto hwnd = FindWindowW(trayloom::barClass, nullptr))
            PostMessageW(hwnd, WM_COMMAND, trayloom::ShowSettings, 0);
        CloseHandle(mutex);
        return 0;
    }
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int result = trayloom::App{}.run(instance);
    if (SUCCEEDED(hr))
        CoUninitialize();
    CloseHandle(mutex);
    return result;
}
