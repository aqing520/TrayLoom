#pragma once
#include <windows.h>
#include <vector>

namespace trayloom {
struct Taskbar {
    RECT bounds{};
    std::vector<RECT> busy;
};
Taskbar scanTaskbar();

// Check from Explorer downwards. Some shell windows are omitted when walking up from a desktop window.
inline bool taskbarAbove(HWND shell, HWND strip) {
    HWND next = shell;
    for (int i = 0; next && i < 32; ++i) {
        next = GetWindow(next, GW_HWNDNEXT);
        if (next && next == strip)
            return true;
    }
    return false;
}
} // namespace trayloom
