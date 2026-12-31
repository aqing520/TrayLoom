#pragma once
#include "painter.h"

namespace trayloom {
struct PanelView : Painter {
    PanelState& ui;
    const Frame& s;
    Prefs prefs;
    Module m;
    const wchar_t* tr(const wchar_t* zh, const wchar_t* en) const { return prefs.tr(zh, en); }
    void section(const wstring& title, float y, float half = 38);
    void row(const wstring& key, const wstring& value, float y, unsigned color = 0);
    void control(int id, int x, int y, int width, int height, bool selected = false);
    void button(int id, int x, int y, int w, int h, const wstring& label, bool fill = false, bool bold = false);
    void header();
    void ring(double value);
    void stat(int n, const wchar_t* icon, const wstring& label, const wstring& value);
    void overview();

    bool paired() const;
    bool latency() const;
    bool memoryChart() const;
    wstring formatValue(double v) const;
    wstring historyTitle() const;
    const Series& series() const;
    wstring age(Tick ms) const;
    void chart(int top);

    void processes(int start);
    void processorDetails();
    void gpuEngines();
    void fpsChart();
    void ipField(const wchar_t* key, const wstring& value, float y, float width = 219);
    void networkDetails();
    void diskDetails();
    void batteryDetails();
    void sensors();
    void deviceIcon(DeviceKind kind, float x, float y);
    void bluetooth();
    void detailPage();

    void toggle(int id, int x, int y, int w, const wchar_t* title, bool enabled);
    void option(int id, int y, const wstring& title, const wstring& value);
    void choices(int id, int y, const wchar_t* title, std::array<const wchar_t*, 3> labels, int selected);
    void about();
    void settings();
    void dashboard(const std::array<History, Count>& history);
};
} // namespace trayloom
