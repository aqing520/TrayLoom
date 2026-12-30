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
        return rate(v, m == Net && prefs.bits);
    if (memoryChart())
        return gib(v);
    if (latency())
        return num(v, 1, L" ms");
    if (m == Sensors)
        return degrees(v, prefs.fahrenheit);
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
    if (m == Bluetooth)
        return tr(L"最低电量", L"Lowest battery");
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
        return baseline + (channel ? 1 : -1) * span * float(value(j, channel) / scale);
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
        text(pair ? L"↓ " + formatValue(pt.r.value) + L"    ↑ " + formatValue(pt.r.other) : formatValue(pt.r.value), 94,
             foot, 213, 12, c.text, right, true);
    } else {
        text(wstring(prefs.rangeLabel(ui.range)) + tr(L"前", L" ago"), 15, foot, 80, 11, c.muted);
        if (valid)
            text(pair || latency() ? tr(L"峰值  ", L"Peak  ") + formatValue(peak)
                                   : (m == Sensors && prefs.fahrenheit ? L"32 – " : L"0 – ") + formatValue(scale),
                 86, foot, 150, 11, c.muted, center);
        text(ui.paused ? tr(L"暂停时", L"Paused") : tr(L"现在", L"Now"), 244, foot, 63, 11, c.muted, right);
    }
}

void PanelView::tablePage() {
    const auto& hist = series();
    int height = ui.height(prefs);
    bool aggregate = ui.range >= 5;
    int step = aggregate && paired() ? 42 : 23;
    int rows = (height - 114) / step;
    int pages = std::max(1, (int(hist.count()) + rows - 1) / rows);
    ui.tablePage = std::clamp(ui.tablePage, 0, pages - 1);
    text(tr(L"距采样末尾", L"Time ago"), 16, 57, 85, 11, c.muted);
    if (aggregate) {
        for (int i = 0; i < 3; ++i)
            text(i == 0   ? tr(L"均值", L"Avg")
                 : i == 1 ? tr(L"最低", L"Min")
                          : tr(L"最高", L"Max"),
                 88.f + i * 73, 57, 72, 11, c.muted, right);
    } else {
        text(paired() ? m == Net ? tr(L"下载", L"Download") : tr(L"读取", L"Read") : historyTitle(), 106, 57,
             paired() ? 90.f : 200.f, 12, c.muted, right);
        if (paired())
            text(m == Net ? tr(L"上传", L"Upload") : tr(L"写入", L"Write"), 209, 57, 97, 12, c.muted, right);
    }
    line(15, 70, 307, 70, c.rule);
    for (int i = 0; i < rows; ++i) {
        unsigned j = ui.tablePage * rows + i;
        if (j >= hist.count())
            break;
        auto& pt = hist.at(j);
        float y = 85.f + i * step;
        text(age(pt.ms), 16, y, 77, 12, c.muted);
        if (aggregate) {
            for (int k = 0; k <= (paired() ? 1 : 0); ++k) {
                if (paired())
                    text(k ? L"↑" : L"↓", 75, y + k * 17, 14, 12, c.muted);
                float x = 88;
                for (auto r : {pt.r, pt.low, pt.high}) {
                    text(formatValue(k ? r.other : r.value), x, y + k * 17, 72, 11, c.text, right);
                    x += 73;
                }
            }
        } else {
            text(formatValue(pt.r.value), 106, y, paired() ? 90.f : 200.f, 13, c.text, right);
            if (paired())
                text(formatValue(pt.r.other), 209, y, 97, 13, c.text, right);
        }
    }
    int y = height - 36;
    if (ui.tablePage > 0)
        button(Previous, 14, y, 82, 26, tr(L"上一页", L"Previous"));
    if (ui.tablePage + 1 < pages)
        button(Next, 226, y, 82, 26, tr(L"下一页", L"Next"));
    text(num(ui.tablePage + 1) + L" / " + num(pages), 111, y + 13.f, 100, 12, c.muted, center);
}
} // namespace trayloom
