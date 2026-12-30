#include "engines.h"
#include <pdhmsg.h>
#include <unordered_map>

namespace trayloom {
namespace {
template <class T> bool info(D3DKMT_HANDLE handle, KMTQUERYADAPTERINFOTYPE type, T& data) {
    D3DKMT_QUERYADAPTERINFO q{};
    q.hAdapter = handle;
    q.Type = type;
    q.pPrivateDriverData = &data;
    q.PrivateDriverDataSize = sizeof data;
    return D3DKMTQueryAdapterInfo(&q) == 0;
}
Engine classify(D3DKMT_HANDLE handle, UINT ordinal) {
    D3DKMT_NODEMETADATA meta{};
    meta.NodeOrdinalAndAdapterIndex = ordinal;
    if (!info(handle, KMTQAITYPE_NODEMETADATA, meta))
        return Engine::Other;
    switch (meta.NodeData.EngineType) {
        case DXGK_ENGINE_TYPE_3D:
            return Engine::Graphics;
        case DXGK_ENGINE_TYPE_VIDEO_DECODE:
            return Engine::Decode;
        case DXGK_ENGINE_TYPE_VIDEO_ENCODE:
            return Engine::Encode;
        case DXGK_ENGINE_TYPE_COPY:
            return Engine::Copy;
        default: {
            auto& name = meta.NodeData.FriendlyName;
            wstring label(name, std::find(std::begin(name), std::end(name), L'\0'));
            for (auto& ch : label)
                ch = wchar_t(towlower(ch));
            if (label.find(L"compute") != wstring::npos || label.find(L"cuda") != wstring::npos)
                return Engine::Compute;
            return Engine::Other;
        }
    }
}
void closeAdapter(D3DKMT_HANDLE handle) {
    if (!handle)
        return;
    D3DKMT_CLOSEADAPTER args{handle};
    (void)D3DKMTCloseAdapter(&args);
}
wstring description(D3DKMT_HANDLE handle, size_t number) {
    D3DKMT_DRIVER_DESCRIPTION desc{};
    if (info(handle, KMTQAITYPE_DRIVER_DESCRIPTION, desc) && desc.DriverDescription[0])
        return desc.DriverDescription;
    D3DKMT_ADAPTERREGISTRYINFO legacy{};
    if (info(handle, KMTQAITYPE_ADAPTERREGISTRYINFO, legacy) && legacy.AdapterString[0])
        return legacy.AdapterString;
    return L"GPU " + std::to_wstring(number);
}
std::string busId(D3DKMT_HANDLE handle) {
    // NVML ordinals are unrelated to WDDM enumeration order, even for identical cards.
    D3DKMT_PHYSICAL_ADAPTER_COUNT physical{};
    D3DKMT_ADAPTERADDRESS address{};
    if (!info(handle, KMTQAITYPE_PHYSICALADAPTERCOUNT, physical) || physical.Count != 1 ||
        !info(handle, KMTQAITYPE_ADAPTERADDRESS, address) || address.BusNumber > 255 || address.DeviceNumber > 31 ||
        address.FunctionNumber > 7)
        return {};
    char id[32]{};
    sprintf_s(id, "00000000:%02X:%02X.%X", address.BusNumber, address.DeviceNumber, address.FunctionNumber);
    return id;
}
} // namespace

void Engines::open(int selected) {
    selection = selected;
    D3DKMT_ENUMADAPTERS all{};
    if (D3DKMTEnumAdapters(&all) != 0)
        return;
    struct Card {
        ULONG slot;
        std::string pci;
    };
    std::vector<Card> cards;
    size_t preferred = 0;
    bool foundNvidia = false;
    for (ULONG i = 0; i < all.NumAdapters; ++i) {
        const auto h = all.Adapters[i].hAdapter;
        D3DKMT_ADAPTERTYPE type{};
        // Indirect display adapters may mirror a real GPU's vendor ID and counters.
        if (!info(h, KMTQAITYPE_ADAPTERTYPE, type) || !type.RenderSupported || type.SoftwareDevice ||
            type.IndirectDisplayDevice)
            continue;
        D3DKMT_QUERY_DEVICE_IDS ids{};
        bool nvidia = info(h, KMTQAITYPE_PHYSICALADAPTERDEVICEIDS, ids) && ids.DeviceIds.VendorID == 0x10de;
        if (nvidia && !foundNvidia) {
            preferred = cards.size();
            foundNvidia = true;
        }
        labels.push_back(description(h, cards.size() + 1));
        cards.push_back({i, nvidia ? busId(h) : std::string{}});
    }
    if (!cards.empty()) {
        size_t choice = selected > 0 && size_t(selected) <= cards.size() ? size_t(selected - 1) : preferred;
        const auto& card = cards[choice];
        index = int(choice + 1);
        adapter = all.Adapters[card.slot];
        all.Adapters[card.slot].hAdapter = 0;
        if (!card.pci.empty() &&
            std::count_if(cards.begin(), cards.end(), [&](const Card& c) { return c.pci == card.pci; }) == 1)
            pciId = card.pci;
    }
    for (ULONG i = 0; i < all.NumAdapters; ++i)
        closeAdapter(all.Adapters[i].hAdapter);
    if (!adapter.hAdapter)
        return;

    D3DKMT_SEGMENTSIZEINFO size{};
    if (info(adapter.hAdapter, KMTQAITYPE_GETSEGMENTSIZE, size) && size.DedicatedVideoMemorySize)
        capacity = double(size.DedicatedVideoMemorySize);
    D3DKMT_QUERYSTATISTICS stats{};
    stats.Type = D3DKMT_QUERYSTATISTICS_ADAPTER;
    stats.AdapterLuid = adapter.AdapterLuid;
    if (D3DKMTQueryStatistics(&stats) == 0) {
        const auto& a = stats.QueryResult.AdapterInformation;
        if (a.NodeCount <= 256)
            times.assign(a.NodeCount, -1);
        if (a.NbSegments <= 256)
            segments = a.NbSegments;
    }
}

void Engines::memory(Snapshot& s) const {
    s.vramTotal = capacity;
    double resident = 0, limit = 0;
    for (ULONG i = 0; i < segments; ++i) {
        D3DKMT_QUERYSTATISTICS q{};
        q.Type = D3DKMT_QUERYSTATISTICS_SEGMENT;
        q.AdapterLuid = adapter.AdapterLuid;
        q.QuerySegment.SegmentId = i;
        if (D3DKMTQueryStatistics(&q) != 0)
            return; // Don't publish a partial sum.
        const auto& seg = q.QueryResult.SegmentInformation;
        if (seg.Aperture ||
            (seg.SegmentProperties.SystemMemory && !seg.SegmentProperties.PopulatedByReservedDDRByFirmware))
            continue;
        resident += double(seg.BytesResident);
        limit += double(seg.CommitLimit);
    }
    if (limit > 0) {
        if (s.vramTotal < 0)
            s.vramTotal = limit;
        if (resident <= s.vramTotal)
            s.vram = resident;
    }
}

void Engines::release() {
    closeAdapter(adapter.hAdapter);
    adapter = {};
    labels.clear();
    pciId.clear();
    kinds.clear();
    times.clear();
    index = selection = 0;
    last = retry = 0;
    segments = 0;
    capacity = missing;
}

bool Engines::read(Snapshot& s, bool temperature, int selected, bool detail) {
    const Tick now = GetTickCount64();
    if (selected != selection || (retry && now >= retry))
        release();
    if (!adapter.hAdapter && !retry)
        open(selected);
    s.gpuNames = labels;
    s.gpuIndex = index;
    s.gpuName = index ? labels[index - 1] : L"";
    s.gpuTemp = s.gpuFan = s.mhz = s.watts = s.vram = s.vramTotal = missing;
    s.engineLoad.fill(missing);
    auto& load = s.metrics[GPU].value;
    load = missing;
    if (!adapter.hAdapter) {
        if (!retry)
            retry = now + 30000;
        return false;
    }
    memory(s);
    if (temperature || detail) {
        D3DKMT_ADAPTER_PERFDATA data{};
        if (info(adapter.hAdapter, KMTQAITYPE_ADAPTERPERFDATA, data)) {
            if (temperature && data.Temperature > 0 && data.Temperature < 1500)
                s.gpuTemp = data.Temperature / 10.;
            if (data.FanRPM > 0 && data.FanRPM < 100000)
                s.gpuFan = data.FanRPM;
            else if (detail && !data.FanRPM) {
                // Zero can also mean the driver doesn't expose a tachometer.
                D3DKMT_ADAPTER_PERFDATACAPS caps{};
                if (info(adapter.hAdapter, KMTQAITYPE_ADAPTERPERFDATA_CAPS, caps) && caps.MaxFanRPM > 0 &&
                    caps.MaxFanRPM < 100000)
                    s.gpuFan = 0;
            }
        }
    }
    if (detail) {
        if (kinds.empty())
            for (UINT i = 0; i < times.size(); ++i)
                kinds.push_back(classify(adapter.hAdapter, i));
        D3DKMT_NODE_PERFDATA node{};
        if (info(adapter.hAdapter, KMTQAITYPE_NODEPERFDATA, node) && node.Frequency)
            s.mhz = node.Frequency / 1e6;
    }
    bool valid = false;
    for (ULONG i = 0; i < times.size(); ++i) {
        D3DKMT_QUERYSTATISTICS q{};
        q.Type = D3DKMT_QUERYSTATISTICS_NODE;
        q.AdapterLuid = adapter.AdapterLuid;
        q.QueryNode.NodeId = i;
        if (D3DKMTQueryStatistics(&q) != 0) {
            times[i] = -1;
            continue;
        }
        valid = true;
        auto ticks = q.QueryResult.NodeInformation.GlobalInformation.RunningTime.QuadPart;
        // Busiest engine, with 100 ns running-time ticks and elapsed milliseconds.
        if (last && now > last && times[i] >= 0 && ticks >= times[i]) {
            double usage = std::min(100., (ticks - times[i]) / ((now - last) * 100.));
            load = std::max(load, usage);
            if (detail) {
                auto& category = s.engineLoad[size_t(kinds[i])];
                category = std::max(category, usage);
            }
        }
        times[i] = ticks;
    }
    last = now;
    // Retain the identity for NVML fallback even if WDDM lacks node counters.
    if (!valid && !retry) {
        times.clear();
        retry = now + 30000;
    }
    return valid;
}

void EngineRanking::stopRanking() {
    if (query)
        PdhCloseQuery(query);
    query = nullptr;
    counter = nullptr;
}

std::vector<std::pair<DWORD, double>> EngineRanking::ranking(LUID id) {
    if (!id.HighPart && !id.LowPart)
        return {};
    const bool prime = !query;
    if ((prime && (PdhOpenQueryW(nullptr, 0, &query) ||
                   PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &counter))) ||
        PdhCollectQueryData(query)) {
        stopRanking();
        return {};
    }
    if (prime)
        return {};
    DWORD bytes = 0, count = 0;
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count, nullptr) != PDH_MORE_DATA)
        return {};
    using Item = PDH_FMT_COUNTERVALUE_ITEM_W;
    std::vector<Item> items((bytes + sizeof(Item) - 1) / sizeof(Item));
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count, items.data()))
        return {};

    std::unordered_map<DWORD, double> peak;
    for (DWORD i = 0; i < count; ++i) {
        const auto& item = items[i];
        const auto& value = item.FmtValue;
        if (value.CStatus > PDH_CSTATUS_NEW_DATA || !(value.doubleValue > 0))
            continue;
        DWORD pid, high, low, physical, engine;
        if (swscanf_s(item.szName, L"pid_%lu_luid_0x%lx_0x%lx_phys_%lu_eng_%lu", &pid, &high, &low, &physical,
                      &engine) != 5 ||
            !pid || high != DWORD(id.HighPart) || low != id.LowPart)
            continue;
        // Engines can run concurrently; adding their percentages would overstate usage.
        auto& usage = peak[pid];
        usage = std::max(usage, std::min(100., value.doubleValue));
    }
    std::vector<std::pair<DWORD, double>> rows(peak.begin(), peak.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        return a.second == b.second ? a.first < b.first : a.second > b.second;
    });
    return rows;
}
} // namespace trayloom
