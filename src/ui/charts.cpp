#include "panel_view.h"

namespace trayloom {
using namespace D2D1;

bool PanelView::paired() const {
    return m == Disk || (m == Net && !ui.alternate);
}

bool PanelView::latency() const {
    return m == Net && ui.alternate;
}

bool PanelView::memoryChart() const {
    return m == GPU && ui.alternate;
}

wstring PanelView::formatValue(double v) const {
    if (paired())
        return rate(v);
    if (memoryChart())
        return gib(v);
    if (latency())
        return num(v, 1, L" ms");
    if (m == Sensors)
        return degrees(v);
    return percent(v, 1);
}

wstring PanelView::historyTitle() const {
    if (paired())
        return tr(L"传输速率", L"Throughput");
    if (latency())
        return tr(L"网关延迟", L"Gateway RTT");
    if (memoryChart())
        return tr(L"显存已用", L"VRAM used");
    if (m == Sensors)
        return tr(L"最高温度", L"Peak temp");
    return m == Battery ? tr(L"电池电量", L"Battery level") : tr(L"使用率", L"Usage");
}

const Series& PanelView::series() const {
    static const Series empty;
    return s.view == m && s.range == ui.range && s.alternate == ui.alternate ? s.series : empty;
}

wstring PanelView::age(Tick ms) const {
    double seconds = (s.asOf - ms) * .001;
    if (seconds < 60)
        return num(seconds, 1, tr(L" 秒", L" s"));
    if (seconds < 3600)
        return num(seconds / 60, 1, tr(L" 分", L" min"));
    return num(seconds / 3600, 2, tr(L" 时", L" h"));
}

void PanelView::chart(int top) {
    bool pair = paired();
    auto& hist = series();
    unsigned count = hist.count();
    int h = m == Disk || m == Net ? 86 : 71;
    float baseline = float(top + (pair ? h / 2 : h)), span = baseline - top;
    control(Chart, 14, top, 294, h);
    double peak = 0;
    bool valid = false;
    for (auto& pt : hist.points) {
        valid |= pt.r.value >= 0 || (pair && pt.r.other >= 0);
        peak = std::max(peak, pt.r.value);
        if (pair)
            peak = std::max(peak, pt.r.other);
    }
    double scale = std::max(peak, pair || latency() ? 1. : memoryChart() ? std::max(1., s.vramTotal) : 100.);
    Tick length = spans[ui.range] * 60000ULL;
    Tick gap = ui.range >= 5 ? 125000 : latency() ? 35000 : prefs.period(m) * 1900ULL;
    bool switchable = m == GPU || (m == Net && prefs.probe);
    if (switchable)
        button(Alternate, 12, top - 30, 98, 24, historyTitle() + L"  ⇄", true);
    else
        text(historyTitle(), 15, top - 18.f, 107, 12, c.muted);
    if (ui.range >= 5)
        text(tr(L"每分钟均值", L"Minute avg."), 109, top - 18.f, 100, 11, c.muted, center);
    button(Range, 217, top - 30, 94, 24, prefs.rangeLabel(ui.range), true);
    for (int i = 0; i <= 4; ++i)
        line(15 + i * 73.f, float(top), 15 + i * 73.f, float(top + h), c.rule, .6f);
    line(15, baseline, 307, baseline, c.track);
    if (!valid)
        text(latency() && s.net.probeTime ? tr(L"网关未响应", L"No gateway response")
             : count < 2                  ? tr(L"等待有效采样…", L"Waiting for samples…")
                                          : tr(L"暂无可用数据", L"No data available"),
             15, top + h / 2.f, 292, 12, c.muted, center);
    auto x = [&](unsigned j) { return 307 - 292.f * float(s.asOf - hist.at(j).ms) / float(length); };
    auto value = [&](unsigned j, int channel) {
        auto r = hist.at(j).r;
        return channel ? r.other : r.value;
    };
    auto y = [&](unsigned j, int channel) {
        // Network samples store download first, but upload belongs above the baseline.
        const bool below = pair && (m == Net ? !channel : channel != 0);
        return baseline + (below ? span : -span) * float(value(j, channel) / scale);
    };
    unsigned closest = 0;
    if (ui.cursor >= 0)
        for (unsigned j = 1; j < count; ++j)
            if (std::abs(x(j) - ui.cursor) < std::abs(x(closest) - ui.cursor))
                closest = j;
    for (int channel = 0; channel < (pair ? 2 : 1); ++channel) {
        unsigned color = channel ? c.orange : c.blue;
        unsigned j = 0;
        while (j < count) {
            if (value(j, channel) < 0) {
                ++j;
                continue;
            }
            unsigned first = j++;
            while (j < count && value(j, channel) >= 0 && hist.at(j - 1).ms - hist.at(j).ms <= gap)
                ++j;
            ComPtr<ID2D1PathGeometry> path;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(res.factory->CreatePathGeometry(&path)) && SUCCEEDED(path->Open(&sink))) {
                sink->BeginFigure(Point2F(x(first), baseline), D2D1_FIGURE_BEGIN_FILLED);
                for (auto k = first; k < j; ++k)
                    sink->AddLine(Point2F(x(k), y(k, channel)));
                sink->AddLine(Point2F(x(j - 1), baseline));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(sink->Close()))
                    dc->FillGeometry(path.Get(), ink(color, .25f));
            }
            for (auto k = first + 1; k < j; ++k)
                line(x(k - 1), y(k - 1, channel), x(k), y(k, channel), color, 1.8f);
            if (j - first == 1)
                dc->FillEllipse(Ellipse(Point2F(x(first), y(first, channel)), 2, 2), ink(color));
        }
    }
    float foot = float(top + h + 13);
    if (ui.cursor >= 0 && count && valid) {
        line(x(closest), float(top), x(closest), float(top + h), c.muted);
        for (int k = 0; k <= (pair ? 1 : 0); ++k)
            if (value(closest, k) >= 0) {
                auto dot = Ellipse(Point2F(x(closest), y(closest, k)), 4, 4);
                dc->FillEllipse(dot, ink(k ? c.orange : c.blue));
                dc->DrawEllipse(dot, ink(c.bg), 1.5f);
            }
        auto& pt = hist.at(closest);
        text(age(pt.ms) + tr(L"前", L" ago"), 15, foot, 78, 11, c.muted);
        auto label = formatValue(pt.r.value);
        if (pair)
            label = (m == Disk ? L"R " : L"↓ ") + label + (m == Disk ? L"    W " : L"    ↑ ") + formatValue(pt.r.other);
        text(label, 94, foot, 213, 12, c.text, right, true);
    } else {
        text(wstring(prefs.rangeLabel(ui.range)) + tr(L"前", L" ago"), 15, foot, 80, 11, c.muted);
        if (valid)
            text(pair || latency() ? tr(L"峰值  ", L"Peak  ") + formatValue(peak) : L"0 – " + formatValue(scale), 86,
                 foot, 150, 11, c.muted, center);
        text(ui.paused ? tr(L"暂停时", L"Paused") : tr(L"现在", L"Now"), 244, foot, 63, 11, c.muted, right);
    }
}
} // namespace trayloom
