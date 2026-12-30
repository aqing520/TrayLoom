#pragma once
#include <trayloom/model.h>

namespace trayloom {
class Engines;
int gpuHost();

// Some NVML loaders keep the driver mapped after nvmlShutdown and FreeLibrary.
// The helper owns that mapping and exits on EOF, including when its parent crashes.
class GpuHost {
    HANDLE process = nullptr, request = nullptr, response = nullptr;
    Tick retry = 0;
    std::string target;
    LUID luid{};
    bool exchange(BYTE flags, void* reply, DWORD length);
    bool start();

  public:
    GpuHost() = default;
    GpuHost(const GpuHost&) = delete;
    GpuHost& operator=(const GpuHost&) = delete;
    ~GpuHost() { release(); }
    void release();
    void read(Snapshot& s, bool temperature, bool detail, const Engines& engines);
    std::vector<std::pair<DWORD, double>> ranking(const Engines& engines);
    void select(const Engines& engines);
};
} // namespace trayloom
