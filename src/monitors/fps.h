#pragma once
#include "core/history.h"
#include <memory>

namespace trayloom {
class FpsMonitor {
    struct Trace;
    std::unique_ptr<Trace> trace;
    Trend trend;
    DWORD trendPid = 0;
    Tick trendChain = 0;
    Tick retry = 0;
    bool denied = false;

  public:
    FpsMonitor();
    ~FpsMonitor();
    FpsData sample(DWORD pid, Tick now);
    void reset();
};
} // namespace trayloom
