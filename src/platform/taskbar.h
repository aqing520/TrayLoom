#pragma once
#include <windows.h>
#include <vector>

namespace trayloom {
inline constexpr wchar_t dockClass[] = L"TrayLoom.Dock";
struct Taskbar {
    HWND shell{};
    RECT bounds{};
    std::vector<RECT> busy;
    bool unavailable = false;

    // The Start menu can temporarily hide Explorer's automation tree. Only reuse a
    // previously verified layout on the same taskbar with unchanged geometry.
    bool canReuse(const Taskbar& previous) const {
        return unavailable && shell && shell == previous.shell && !previous.unavailable &&
               EqualRect(&bounds, &previous.bounds);
    }
};
Taskbar scanTaskbar();
} // namespace trayloom
