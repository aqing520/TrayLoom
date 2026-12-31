#pragma once
#include <trayloom/model.h>
#include <memory>

namespace trayloom {
class FpsMonitor {
    struct Trace;
    std::unique_ptr<Trace> trace;
    Tick retry = 0;
    bool denied = false;

  public:
    FpsMonitor();
    ~FpsMonitor();
    FpsData sample(DWORD pid, Tick now);
};
} // namespace trayloom
