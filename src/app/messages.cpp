#include "application.h"
#include <windowsx.h>

namespace trayloom {
namespace {
void trackMouse(HWND hwnd) {
    TRACKMOUSEEVENT ev{sizeof(ev), TME_LEAVE, hwnd, 0};
    TrackMouseEvent(&ev);
}
} // namespace

void Application::key(UINT key) {
    if (key == VK_ESCAPE) {
        if (ui.selectedProcess.pid)
            action(None);
        else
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

LRESULT Application::message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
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
            if (hwnd == bar && pendingUpdate.valid()) {
                pollUpdate();
                if (!IsWindow(hwnd))
                    return 0;
            }
            if (releasePanelAt && !fly && GetTickCount64() >= releasePanelAt) {
                releasePanelAt = 0;
                panel.release();
            }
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
        case WM_LBUTTONDOWN:
            if (hwnd == fly) {
                dismissedOption = None;
                ui.pressedRow = ui.hit(
                    {MulDiv(GET_X_LPARAM(lp), panelWidth, flyWidth), MulDiv(GET_Y_LPARAM(lp), panelWidth, flyWidth)});
                ui.pressedProcess = ui.selectedProcess;
                if (ui.pressedRow >= ProcessRow && ui.pressedRow < ProcessRow + 8)
                    ui.pressedProcess = ui.paintedRows[ui.pressedRow - ProcessRow];
            }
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
                    const bool dismissed = id == dismissedOption;
                    dismissedOption = None;
                    bool same = true;
                    if (id == EndProcess)
                        same = ui.pressedRow == id && ui.pressedProcess == ui.selectedProcess;
                    if (id >= ProcessRow && id < ProcessRow + 8)
                        same = ui.pressedRow == id && ui.pressedProcess == ui.paintedRows[id - ProcessRow];
                    ui.pressedRow = None;
                    if (!dismissed && same)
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
            if (hwnd == fly && !(ui.focus == EndProcess && (lp & (1L << 30))))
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

LRESULT CALLBACK Application::dispatch(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto app = reinterpret_cast<Application*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return app ? app->message(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}
} // namespace trayloom
