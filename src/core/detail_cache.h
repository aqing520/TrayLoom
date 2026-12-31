#pragma once
#include <trayloom/model.h>
#include <memory>

namespace trayloom {
// UI thread only. Keep one detail frame per visited module, without the
// dashboard history rings. Never feed these frames back into measurements.
class DetailCache {
    std::array<std::unique_ptr<Frame>, Count> pages;

  public:
    void invalidate(const Prefs& before, const Prefs& after) {
        if (before.trackFps() != after.trackFps())
            pages[GPU].reset();
        if (before.graphics != after.graphics || before.gpuTemp != after.gpuTemp) {
            pages[GPU].reset();
            pages[Sensors].reset();
        }
        if (before.volume != after.volume)
            pages[Disk].reset();
        if (before.adapter != after.adapter || before.publicIp != after.publicIp || before.probe != after.probe)
            pages[Net].reset();
        if (before.cpuTemp != after.cpuTemp || before.cores != after.cores)
            pages[CPU].reset();
        if (before.merge != after.merge || before.rows != after.rows)
            for (Module m : {CPU, GPU, RAM, Net, Disk})
                if (pages[m]) {
                    pages[m]->top.clear();
                    pages[m]->compressed = missing;
                }
    }
    void update(const Frame& live, unsigned visit) {
        Module m = live.view;
        if (live.paused || live.visit != visit)
            return;
        // An unplug or interface change can occur with the panel closed.
        if (pages[Net]) {
            const auto& saved = pages[Net]->net;
            const auto& net = live.net;
            if (net.interfaces != saved.interfaces ||
                (net.localReady && saved.localReady &&
                 (net.wifi.ssid != saved.wifi.ssid || net.gateway != saved.gateway ||
                  net.address.v4 != saved.address.v4)))
                pages[Net].reset();
        }
        if (m != GPU && pages[GPU])
            pages[GPU]->fps = live.fps;
        if (m >= Count)
            return;
        auto& page = pages[m];
        if (!page)
            page = std::make_unique<Frame>();
        const bool opening = page->view == m && page->visit != visit;
        const auto metric = page->metrics[m];
        std::vector<double> oldCores;
        if (opening && m == CPU && live.cores.empty())
            oldCores = std::move(page->cores);
        // The first delta after a page switch has no process baseline yet.
        std::vector<Process> previous;
        if (live.rankWarming && (m != Net || page->networkRank == live.networkRank))
            previous = std::move(page->top);
        *page = live;
        if (m != GPU)
            page->fps = {};
        if (m != Net)
            page->net = {};
        if (m != Bluetooth)
            page->devices.clear();
        if (m != CPU)
            page->cores.clear();
        // Delta counters need two samples after an inactive module restarts.
        // Only bridge the first frame, never an ongoing failure or disconnect.
        if (opening && live.metrics[m].value < 0 && metric.value >= 0 &&
            (m == CPU || (m == GPU && !live.gpuName.empty()) || (m == Net && !live.net.adapter.empty()) ||
             (m == Disk && live.disk.total > 0))) {
            page->metrics[m] = metric;
            if (m == CPU && page->cores.empty())
                page->cores = std::move(oldCores);
        }
        if (live.rankWarming)
            page->top = std::move(previous);
    }
    const Frame& display(Module m, const Prefs& p, const Frame& live) const {
        if (auto page = get(m))
            return *page;
        static const Frame empty;
        if ((m == Net && p.adapter != live.adapter) || (m == GPU && p.graphics != live.graphics) ||
            (m == Disk && p.volume != live.volume))
            return empty;
        return live;
    }
    const Frame* get(Module m) const { return m < Count ? pages[m].get() : nullptr; }
};
} // namespace trayloom
