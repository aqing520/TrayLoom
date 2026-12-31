#include "panel_view.h"

namespace trayloom {
using namespace D2D1;

constexpr float pi = 3.14159265f;
void PanelView::section(const wstring& title, float y, float half) {
    line(14, y, 161 - half, y, c.rule);
    line(161 + half, y, 308, y, c.rule);
    text(title, 161 - half, y, 2 * half, 11, c.muted, center);
}

void PanelView::row(const wstring& key, const wstring& value, float y, unsigned color) {
    if (color)
        box(17, y - 4, 8, 8, 2, color);
    text(key, color ? 32.f : 17.f, y, 140, 13, c.text);
    text(value.empty() ? L"—" : value, 129, y, 176, 13, c.text, right, true);
}

void PanelView::control(int id, int x, int y, int width, int height, bool selected) {
    ui.controls.push_back({{x, y, x + width, y + height}, id});
    auto rect = RoundedRect(RectF(float(x), float(y), float(x + width), float(y + height)), 5, 5);
    if (selected || ui.hover == id)
        dc->FillRoundedRectangle(rect, ink(c.selected, selected ? 1.f : .6f));
    if (ui.focus == id)
        dc->DrawRoundedRectangle(rect, ink(c.blue), 1.5f);
}

void PanelView::button(int id, int x, int y, int w, int h, const wstring& label, bool fill, bool bold) {
    control(id, x, y, w, h, fill);
    bool dropdown = id == Range || id == More || id == Device;
    if (dropdown)
        text(L"\xe70d", float(x + w - 20), y + h / 2.f, 16, 10, c.muted, center, false, true);
    text(label, float(x), y + h / 2.f, float(w - (dropdown ? 21 : 0)), 12, bold || fill ? c.text : c.muted, center,
         bold);
}

void PanelView::header() {
    bool settings = m == Settings;
    control(settings ? Back : Pin, 9, 6, 30, 28, !settings && ui.pinned);
    text(settings ? L"\xe72b" : ui.pinned ? L"\xe77a" : L"\xe718", 9, 20, 30, 15, c.muted, center, false, true);
    if (m < Count) {
        control(ToDashboard, 43, 6, 30, 28);
        text(L"\xe80f", 43, 20, 30, 14, c.muted, center, false, true);
    }
    text(wstring(prefs.name(m)) + (ui.paused   ? tr(L"  ·  暂停", L"  ·  Paused")
                                   : ui.cached ? tr(L"  ·  更新中", L"  ·  Updating")
                                               : L""),
         74, 20, 174, 15, c.text, center, true);
    control(settings ? Close : Gear, 283, 6, 30, 28);
    text(settings ? L"\xe711" : L"\xe713", 283, 20, 30, 15, c.muted, center, false, true);
}

void PanelView::ring(double value) {
    constexpr float x = 78, y = 97, radius = 45;
    dc->DrawEllipse(Ellipse(Point2F(x, y), radius, radius), ink(c.track), 9);
    if (value > 0) {
        const float angle = float(std::min(100., value)) * 2 * pi / 100;
        auto point = [&](float a) { return Point2F(x + radius * std::sin(a), y - radius * std::cos(a)); };
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(res.factory->CreatePathGeometry(&path)) && SUCCEEDED(path->Open(&sink))) {
            sink->BeginFigure(point(0), D2D1_FIGURE_BEGIN_HOLLOW);
            for (int n = 1; n <= 2; ++n)
                sink->AddArc(ArcSegment(point(angle * n / 2), SizeF(radius, radius), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                        D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (SUCCEEDED(sink->Close())) {
                dc->DrawGeometry(path.Get(), ink(c.blue), 9);
                for (float a : {0.f, angle})
                    dc->FillEllipse(Ellipse(point(a), 4.5f, 4.5f), ink(c.blue));
            }
        }
    }
    text(percent(value), x - 40, y, 80, 22, c.text, center, true);
}

void PanelView::stat(int n, const wchar_t* icon, const wstring& label, const wstring& value) {
    float y = 57.f + 39 * n;
    text(icon, 148, y + 2, 23, 15, c.muted, center, false, true);
    text(value, 179, y - 4, 133, 14, c.text, left, true);
    text(label, 179, y + 12, 133, 11, c.muted);
}

void PanelView::overview() {
    if (m == Net || m == Disk) {
        for (int i : {0, 1}) {
            float x = 15.f + i * 151;
            box(x + 2, 62, 28, 32, 7, i ? c.orange : c.blue, .13f);
            if (m == Disk)
                text(i ? L"W" : L"R", x + 2, 78, 28, 15, c.text, center, true);
            else
                text(i ? L"\xe74a" : L"\xe74b", x + 2, 78, 28, 15, c.text, center, false, true);
            text(rate(i ? s.metrics[m].other : s.metrics[m].value), x + 39, 69, 104, 18, c.text, left, true);
            text(m == Net ? (i ? tr(L"上传", L"Upload") : tr(L"下载", L"Download"))
                          : (i ? tr(L"写入", L"Write") : tr(L"读取", L"Read")),
                 x + 39, 89, 100, 12, c.muted);
            box(x + 39, 102, 38, 2, 1, i ? c.orange : c.blue);
        }
        return;
    }
    ring(s.metrics[m].value);
    auto temp = [&](bool on, double t) {
        return !on ? wstring(tr(L"已关闭", L"Off")) : t < 0 ? wstring(tr(L"不可用", L"Unavailable")) : degrees(t);
    };
    if (m == CPU) {
        auto label = (s.cpuTemp >= 0 ? s.sensors.source : s.sensors.status);
        stat(0, L"\xe9ca", !prefs.cpuTemp || label.empty() ? tr(L"温度", L"Temperature") : label.get(prefs.english),
             temp(prefs.cpuTemp, s.cpuTemp));
        stat(1, L"\xe9d9", tr(L"平均频率（估算）", L"Avg. clock (est.)"), num(s.ghz, 2, L" GHz"));
        Tick mins = GetTickCount64() / 60000;
        stat(2, L"\xe823", tr(L"系统运行时间", L"Uptime"),
             std::to_wstring(mins / 60) + tr(L" 时 ", L" h ") + std::to_wstring(mins % 60) + tr(L" 分", L" min"));
    } else if (m == GPU) {
        stat(0, L"\xe9ca", tr(L"温度", L"Temperature"), temp(prefs.gpuTemp, s.gpuTemp));
        stat(1, L"\xe950", tr(L"显存已用", L"VRAM used"), gib(s.vram));
        stat(2, L"\xe945", tr(L"功耗", L"Power"), num(s.watts, 1, L" W"));
    } else if (m == RAM) {
        stat(0, L"\xe950", tr(L"正在使用", L"In use"), gib(s.ram));
        stat(1, L"\xe9d9", tr(L"可用", L"Available"), s.ramTotal > 0 ? gib(s.ramTotal - s.ram) : L"—");
        stat(2, L"\xe964", tr(L"物理内存", L"Physical memory"), gib(s.ramTotal));
    } else {
        const auto& pack = s.pack;
        bool charging = pack.charging || (s.power.BatteryFlag != 255 && (s.power.BatteryFlag & 8));
        double minutes = charging ? pack.minutes()
                         : s.power.BatteryLifeTime == DWORD(-1) || s.metrics[Battery].value < 0
                             ? missing
                             : s.power.BatteryLifeTime / 60.;
        if (minutes < 0 && !charging && pack.discharging && pack.watts > 0 && pack.charge >= 0)
            minutes = pack.charge * .06 / pack.watts;
        stat(0, L"\xe823", charging ? tr(L"预计充满", L"Time to full (est.)") : tr(L"预计续航", L"Time left (est.)"),
             minutes >= 60 ? num(std::floor(minutes / 60), 0, tr(L" 时 ", L" h ")) +
                                 num(std::fmod(std::floor(minutes), 60.), 0, tr(L" 分", L" min"))
                           : num(minutes, 0, tr(L" 分钟", L" min")));
        stat(1, L"\xe945",
             charging           ? tr(L"充电功率", L"Charge power")
             : pack.discharging ? tr(L"放电功率", L"Discharge power")
                                : tr(L"电池功率", L"Battery power"),
             num(pack.watts, 1, L" W"));
        stat(2, L"\xe83f", tr(L"供电状态", L"Power status"),
             s.metrics[Battery].value < 0 ? L"—"
             : charging                   ? tr(L"充电中", L"Charging")
             : s.power.ACLineStatus == 1  ? tr(L"接通电源", L"Plugged in")
             : s.power.ACLineStatus == 0  ? tr(L"使用电池", L"On battery")
                                          : L"—");
    }
}
} // namespace trayloom
