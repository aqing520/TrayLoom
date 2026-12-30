#pragma once
#include <trayloom/model.h>
#include <winternl.h>
#include <d3dkmthk.h>
#include <pdh.h>
#include <utility>

namespace trayloom {
// Keep only the selected WDDM adapter open. PDH is needed only for process detail.
class Engines {
    D3DKMT_ADAPTERINFO adapter{};
    std::vector<wstring> labels;
    std::string pciId;
    int selection = 0, index = 0;
    Tick retry = 0, last = 0;
    std::vector<LONGLONG> times;
    std::vector<Engine> kinds;
    ULONG segments = 0;
    double capacity = missing;
    void open(int selected);
    void memory(Snapshot& s) const;

  public:
    Engines() = default;
    Engines(const Engines&) = delete;
    Engines& operator=(const Engines&) = delete;
    ~Engines() { release(); }
    void release();
    bool read(Snapshot& s, bool temperature, int selected, bool detail);
    bool useNvml() const { return !pciId.empty(); }
    const std::string& nvmlBusId() const { return pciId; }
    LUID luid() const { return adapter.AdapterLuid; }
};
class EngineRanking {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER counter = nullptr;

  public:
    ~EngineRanking() { stopRanking(); }
    std::vector<std::pair<DWORD, double>> ranking(LUID id);
    void stopRanking();
};
} // namespace trayloom
