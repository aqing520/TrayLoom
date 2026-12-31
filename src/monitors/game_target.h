#pragma once
#include "fps.h"

namespace trayloom {
// The worker owns tracking. Only copy readings into the UI snapshot.
class GameTarget {
    FpsMonitor monitor;
    HWND target{};
    DWORD pid = 0;
    wstring name;
    Tick due = 0;

  public:
    Tick update(FpsData& data, Tick now, bool enabled);
};

// Recheck focus and the actual monitor before displaying a sample.
HWND fullscreenTarget(DWORD pid);
} // namespace trayloom
