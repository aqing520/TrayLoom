#include "application.h"
#include "ui/theme.h"
#include <windowsx.h>

namespace trayloom {
void Application::shapeMenu(HWND popup) const {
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

int Application::choose(int id, Selection options) {
    auto it = std::find_if(ui.controls.begin(), ui.controls.end(), [id](auto& c) { return c.action == id; });
    if (it == ui.controls.end() || menuOpen)
        return -1;
    RECT bounds{};
    if (!GetWindowRect(fly, &bounds))
        return -1;
    int x = bounds.left + MulDiv(it->box.right, flyWidth, panelWidth);
    int y = bounds.top + MulDiv(it->box.bottom, flyWidth, panelWidth);
    TPMPARAMS placement{sizeof(placement)};
    placement.rcExclude = {bounds.left + MulDiv(it->box.left, flyWidth, panelWidth),
                           bounds.top + MulDiv(it->box.top, flyWidth, panelWidth), x, y};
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
    UINT result =
        TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_NONOTIFY | TPM_VERTICAL, x, y, fly, &placement);
    // A click outside a menu dismisses it on button-down. The panel still
    // receives the release, sometimes with the original press queued too.
    if (!result && original == fly && generation == visit) {
        MSG next{};
        POINT pt{};
        if (PeekMessageW(&next, original, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE)) {
            pt = {bounds.left + GET_X_LPARAM(next.lParam), bounds.top + GET_Y_LPARAM(next.lParam)};
            if (PtInRect(&placement.rcExclude, pt) &&
                PeekMessageW(&next, original, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE))
                dismissedOption = id;
        } else if ((GetKeyState(VK_LBUTTON) & 0x8000) && GetCursorPos(&pt) && PtInRect(&placement.rcExclude, pt))
            dismissedOption = id;
    }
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

void Application::menu(HWND owner) {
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
    UINT id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, owner, nullptr);
    DestroyMenu(menu);
    PostMessageW(owner, WM_NULL, 0, 0);
    menuOpen = false;
    command(id);
}
} // namespace trayloom
