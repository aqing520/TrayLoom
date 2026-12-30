#include "taskbar.h"
#include <string>
#include <ole2.h>
#include <uiautomation.h>
#include <wrl/client.h>

namespace trayloom {
using Microsoft::WRL::ComPtr;
namespace {
struct Explorer {
    ComPtr<IUIAutomation> ui;
    ComPtr<IUIAutomationCondition> all;
    ComPtr<IUIAutomationCacheRequest> cache;
    Taskbar result;
    RECT tray{};
    bool frame = false, start = false, buttons = false;
    enum Level { Shell, Host, Frame };
    bool children(IUIAutomationElement* parent, Level level) {
        ComPtr<IUIAutomationElementArray> list;
        int n = 0;
        if (FAILED(parent->FindAllBuildCache(TreeScope_Children, all.Get(), cache.Get(), &list)) || !list ||
            FAILED(list->get_Length(&n)))
            return false;
        for (int i = 0; i < n; ++i) {
            ComPtr<IUIAutomationElement> child;
            BSTR id = nullptr;
            BOOL off = FALSE;
            RECT raw{}, rect{};
            if (FAILED(list->GetElement(i, &child)) || !child || FAILED(child->get_CachedIsOffscreen(&off)))
                return false;
            if (off)
                continue;
            if (FAILED(child->get_CachedClassName(&id)))
                return false;
            std::wstring type = id ? id : L"";
            SysFreeString(id);
            if (level == Shell && type == L"Windows.UI.Input.InputSite.WindowClass") {
                if (!children(child.Get(), Host))
                    return false;
                continue;
            }
            // A transient XAML tooltip host can cover half the taskbar in UIA even
            // when its only visible content is above the notification area.
            if (level == Shell && (type == L"ReBarWindow32" || type == L"Xaml_WindowedPopupClass" || type == dockClass))
                continue;
            if (FAILED(child->get_CachedBoundingRectangle(&raw)) || !IntersectRect(&rect, &raw, &result.bounds))
                return false;
            if (level == Frame) {
                start |= type == L"ToggleButton" || type == L"StartButton";
                buttons |= type == L"Taskbar.TaskListButtonAutomationPeer";
            } else if (type == L"Taskbar.TaskbarFrameAutomationPeer") {
                if (frame || !EqualRect(&result.bounds, &rect) || !children(child.Get(), Frame))
                    return false;
                frame = true;
                continue;
            } else if (type == L"TrayNotifyWnd" || type.starts_with(L"SystemTray.")) {
                UnionRect(&tray, &tray, &rect);
                continue;
            }
            result.busy.push_back(rect);
        }
        return true;
    }
    bool scan(HWND bar) {
        ComPtr<IUIAutomationElement> root;
        if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ui))) ||
            FAILED(ui->ElementFromHandle(bar, &root)) || !root || FAILED(ui->CreateTrueCondition(&all)) ||
            FAILED(ui->CreateCacheRequest(&cache)))
            return false;
        for (auto prop : {UIA_ClassNamePropertyId, UIA_BoundingRectanglePropertyId, UIA_IsOffscreenPropertyId})
            if (FAILED(cache->AddProperty(prop)))
                return false;
        if (!children(root.Get(), Shell) || !frame || !start || !buttons || IsRectEmpty(&tray))
            return false;
        result.busy.push_back(tray);
        return true;
    }
};
} // namespace
Taskbar scanTaskbar() {
    Explorer explorer;
    auto& result = explorer.result;
    HWND shell = FindWindowW(L"Shell_TrayWnd", nullptr);
    RECT work{}, check{};
    const RECT& b = result.bounds;
    if (!shell || !IsWindowVisible(shell) || !GetWindowRect(shell, &result.bounds) ||
        !SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0) || b.left || b.right != GetSystemMetrics(SM_CXSCREEN) ||
        !((b.bottom == GetSystemMetrics(SM_CYSCREEN) && b.top >= work.bottom) || (b.top == 0 && b.bottom <= work.top)))
        return {};
    result.shell = shell;
    if (!explorer.scan(shell)) {
        if (!GetWindow(shell, GW_CHILD) ||
            (!explorer.frame && !explorer.start && result.busy.empty() && IsRectEmpty(&explorer.tray)))
            return {shell, b, {}, true};
        return {};
    }
    if (!GetWindowRect(shell, &check) || !EqualRect(&check, &b))
        return {};
    // Independent overlays aren't part of Explorer's automation tree.
    HWND old = FindWindowW(nullptr, L"Pulse · 任务栏");
    RECT oldRect{}, overlap{};
    if (old && IsWindowVisible(old) && GetWindowRect(old, &oldRect) && IntersectRect(&overlap, &b, &oldRect))
        result.busy.push_back(overlap);
    return result;
}
} // namespace trayloom
