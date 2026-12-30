#pragma once
#include <windows.h>
#include <vector>

namespace trayloom {
struct Taskbar {
    RECT bounds{};
    std::vector<RECT> busy;
};
Taskbar scanTaskbar();
} // namespace trayloom
