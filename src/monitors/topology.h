#pragma once
#include <trayloom/model.h>
#include <set>

namespace trayloom {
inline CpuTopology describeCores(std::vector<CoreInfo> logical) {
    CpuTopology result;
    std::set<unsigned> seen;
    for (auto core : logical) {
        if (core.efficiency < 0)
            return {};
        seen.insert(core.physical);
        if (result.slow < 0 || core.efficiency < result.slow)
            result.slow = core.efficiency;
        result.fast = std::max(result.fast, core.efficiency);
    }
    result.physical = unsigned(seen.size());
    result.logical = std::move(logical);
    return result;
}
inline CpuTopology cpuTopology(size_t count) {
    ULONG size = 0;
    GetSystemCpuSetInformation(nullptr, 0, &size, nullptr, 0);
    if (!size || size > 1024 * 1024)
        return {};
    std::vector<BYTE> data(size);
    using Info = SYSTEM_CPU_SET_INFORMATION;
    if (!GetSystemCpuSetInformation(reinterpret_cast<Info*>(data.data()), size, &size, nullptr, 0))
        return {};
    std::vector<CoreInfo> logical(count);
    for (ULONG pos = 0; pos < size;) {
        if (size - pos < sizeof(Info))
            return {};
        auto& info = *reinterpret_cast<const Info*>(data.data() + pos);
        if (info.Size < sizeof(Info) || info.Size > size - pos)
            return {};
        if (info.Type == CpuSetInformation) {
            auto& c = info.CpuSet;
            // Per-processor times have no group ID. Do not guess across groups.
            if (c.Group || c.LogicalProcessorIndex >= count)
                return {};
            logical[c.LogicalProcessorIndex] = {c.CoreIndex, c.EfficiencyClass};
        }
        pos += info.Size;
    }
    return describeCores(std::move(logical));
}
} // namespace trayloom
