#include "ui.h"
#include <ole2.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <delayimp.h>
#include <map>
#include <span>
#include <shellapi.h>

namespace trayloom {
using Microsoft::WRL::ComPtr;
using namespace D2D1;
struct Panel::Resources {
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> writer;
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    std::map<int, ComPtr<IDWriteTextFormat>> formats;
    std::map<std::pair<DWORD, wstring>, ComPtr<ID2D1Bitmap>> icons;
    ID2D1Bitmap* processIcon(const Process& row) {
        if (icons.size() >= 64)
            icons.clear();
        auto [it, created] = icons.try_emplace({row.pid, row.name});
        auto& image = it->second;
        if (!created)
            return image.Get();
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, row.pid);
        if (!h)
            return nullptr;
        wchar_t path[MAX_PATH]{};
        DWORD size = MAX_PATH;
        bool ok = QueryFullProcessImageNameW(h, 0, path, &size) != FALSE;
        CloseHandle(h);
        if (!ok || size < 3 || path[1] != L':')
            return nullptr;
        wchar_t root[] = {path[0], L':', L'\\', 0};
        if (GetDriveTypeW(root) != DRIVE_FIXED)
            return nullptr;
        HICON icon{};
        if (ExtractIconExW(path, 0, &icon, nullptr, 1) != 1 || !icon)
            return nullptr;
        BITMAPINFO b{};
        b.bmiHeader = {sizeof(BITMAPINFOHEADER), 32, -32, 1, 32, BI_RGB};
        HDC dc = CreateCompatibleDC(nullptr);
        void* data = nullptr;
        auto bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, &data, nullptr, 0);
        if (bmp) {
            auto old = SelectObject(dc, bmp);
            memset(data, 0, 4096);
            DrawIconEx(dc, 0, 0, icon, 32, 32, 0, nullptr, DI_NORMAL);
            GdiFlush();
            target->CreateBitmap(
                SizeU(32, 32), data, 128,
                BitmapProperties(PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &image);
            SelectObject(dc, old);
            DeleteObject(bmp);
        }
        DeleteDC(dc);
        DestroyIcon(icon);
        return image.Get();
    }
    bool init() {
        auto props = RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                            PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) &&
               SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
                                             reinterpret_cast<IUnknown**>(writer.GetAddressOf()))) &&
               SUCCEEDED(factory->CreateDCRenderTarget(&props, &target)) &&
               SUCCEEDED(target->CreateSolidColorBrush(ColorF(0u), &brush));
    }
    IDWriteTextFormat* font(int size, bool bold, bool icon) {
        auto& f = formats[size + (bold ? 100 : 0) + (icon ? 200 : 0)];
        if (!f) {
            if (FAILED(writer->CreateTextFormat(icon ? L"Segoe MDL2 Assets" : L"Segoe UI", nullptr,
                                                bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, float(size),
                                                L"zh-CN", &f)))
                return nullptr;
            f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER};
            ComPtr<IDWriteInlineObject> mark;
            if (SUCCEEDED(writer->CreateEllipsisTrimmingSign(f.Get(), &mark)))
                f->SetTrimming(&trim, mark.Get());
        }
        return f.Get();
    }
};
namespace {
constexpr auto left = DWRITE_TEXT_ALIGNMENT_LEADING, center = DWRITE_TEXT_ALIGNMENT_CENTER,
               right = DWRITE_TEXT_ALIGNMENT_TRAILING;
constexpr float pi = 3.14159265f;
struct Painter {
    Panel::Resources& res;
    Theme c;
    ID2D1DCRenderTarget* dc;
    ID2D1SolidColorBrush* ink(unsigned rgb, float alpha = 1) {
        res.brush->SetColor(ColorF(rgb, alpha));
        return res.brush.Get();
    }
    void text(const wstring& msg, float x, float mid, float w, int size, unsigned color,
              DWRITE_TEXT_ALIGNMENT align = left, bool bold = false, bool icon = false) {
        auto f = res.font(size, bold, icon);
        if (!f)
            return;
        f->SetTextAlignment(align);
        dc->DrawTextW(msg.c_str(), UINT32(msg.size()), f, RectF(x, mid - size, x + w, mid + size), ink(color),
                      D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    void line(float x, float y, float x2, float y2, unsigned color, float width = 1) {
        dc->DrawLine(Point2F(x, y), Point2F(x2, y2), ink(color), width);
    }
    void box(float x, float y, float w, float h, float radius, unsigned color, float opacity = 1) {
        dc->FillRoundedRectangle(RoundedRect(RectF(x, y, x + w, y + h), radius, radius), ink(color, opacity));
    }
};
struct View : Painter {
    PanelState& ui;
    const Frame& s;
    Prefs prefs;
    Module m;
    const wchar_t* tr(const wchar_t* zh, const wchar_t* en) const { return prefs.tr(zh, en); }
    void section(const wstring& title, float y, float half = 38) {
        line(14, y, 161 - half, y, c.rule);
        line(161 + half, y, 308, y, c.rule);
        text(title, 161 - half, y, 2 * half, 11, c.muted, center);
    }
    void row(const wstring& key, const wstring& value, float y, unsigned color = 0) {
        if (color)
            box(17, y - 4, 8, 8, 2, color);
        text(key, color ? 32.f : 17.f, y, 140, 13, c.text);
        text(value.empty() ? L"—" : value, 129, y, 176, 13, c.text, right, true);
    }
    void control(int id, int x, int y, int width, int height, bool selected = false) {
        ui.controls.push_back({{x, y, x + width, y + height}, id});
        auto rect = RoundedRect(RectF(float(x), float(y), float(x + width), float(y + height)), 5, 5);
        if (selected || ui.hover == id)
            dc->FillRoundedRectangle(rect, ink(c.selected, selected ? 1.f : .6f));
        if (ui.focus == id)
            dc->DrawRoundedRectangle(rect, ink(c.blue), 1.5f);
    }
    void button(int id, int x, int y, int w, int h, const wstring& label, bool fill = false, bool bold = false) {
        control(id, x, y, w, h, fill);
        bool dropdown = id == Range || id == More || id == Device;
        if (dropdown)
            text(L"\xe70d", float(x + w - 20), y + h / 2.f, 16, 10, c.muted, center, false, true);
        text(label, float(x), y + h / 2.f, float(w - (dropdown ? 21 : 0)), 12, bold || fill ? c.text : c.muted, center,
             bold);
    }
    void header() {
        bool settings = m == Settings;
        control(settings || ui.table ? Back : Pin, 9, 6, 30, 28, !settings && !ui.table && ui.pinned);
        text(settings || ui.table ? L"\xe72b"
             : ui.pinned          ? L"\xe77a"
                                  : L"\xe718",
             9, 20, 30, 15, c.muted, center, false, true);
        if (m < Count && !ui.table) {
            control(ToDashboard, 43, 6, 30, 28);
            text(L"\xe80f", 43, 20, 30, 14, c.muted, center, false, true);
        }
        text(wstring(prefs.name(m)) + (ui.table    ? tr(L"  ·  采样数据", L"  ·  Samples")
                                       : ui.paused ? tr(L"  ·  暂停", L"  ·  Paused")
                                       : ui.cached ? tr(L"  ·  更新中", L"  ·  Updating")
                                                   : L""),
             74, 20, 174, 15, c.text, center, true);
        control(settings ? Close : Gear, 283, 6, 30, 28);
        text(settings ? L"\xe711" : L"\xe713", 283, 20, 30, 15, c.muted, center, false, true);
    }
    void ring(double value) {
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
                    sink->AddArc(ArcSegment(point(angle * n / 2), SizeF(radius, radius), 0,
                                            D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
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
    void stat(int n, const wchar_t* icon, const wstring& label, const wstring& value) {
        float y = 57.f + 39 * n;
        text(icon, 148, y + 2, 23, 15, c.muted, center, false, true);
        text(value, 179, y - 4, 133, 14, c.text, left, true);
        text(label, 179, y + 12, 133, 11, c.muted);
    }
    void overview() {
        if (m == Net || m == Disk) {
            for (int i : {0, 1}) {
                float x = 15.f + i * 151;
                box(x + 2, 62, 28, 32, 7, i ? c.orange : c.blue, .13f);
                text(i ? L"\xe74a" : L"\xe74b", x + 2, 78, 28, 15, c.text, center, false, true);
                text(rate(i ? s.metrics[m].other : s.metrics[m].value, m == Net && prefs.bits), x + 39, 69, 104, 18,
                     c.text, left, true);
                text(m == Net ? (i ? tr(L"上传", L"Upload") : tr(L"下载", L"Download"))
                              : (i ? tr(L"写入", L"Write") : tr(L"读取", L"Read")),
                     x + 39, 89, 100, 12, c.muted);
                box(x + 39, 102, 38, 2, 1, i ? c.orange : c.blue);
            }
            return;
        }
        if (m == Sensors || m == Bluetooth) {
            bool thermal = m == Sensors;
            text(thermal ? degrees(s.metrics[m].value, prefs.fahrenheit) : percent(s.metrics[m].value), 14, 79, 149, 30,
                 c.text, center, true);
            text(thermal ? tr(L"最高温度", L"Peak temp") : tr(L"已连接设备最低电量", L"Lowest battery"), 14, 110, 149,
                 12, c.muted, center);
            text(thermal ? L"CPU" : tr(L"已连接", L"Connected"), 179, 65, 115, 12, c.muted);
            text(thermal ? degrees(s.sensors.cpu, prefs.fahrenheit) : num(s.connected, 0, tr(L" 台", L"")), 179, 86,
                 125, 16, c.text, left, true);
            text(thermal ? L"GPU" : tr(L"系统设备记录", L"Known devices"), 179, 111, 130, 12, c.muted);
            text(thermal ? degrees(s.gpuTemp >= 0 ? s.gpuTemp : s.sensors.gpu, prefs.fahrenheit)
                         : num(double(s.devices.size()), 0, tr(L" 台", L"")),
                 179, 132, 125, 16, c.text, left, true);
            return;
        }
        ring(s.metrics[m].value);
        auto temp = [&](bool on, double t) {
            return !on     ? wstring(tr(L"已关闭", L"Off"))
                   : t < 0 ? wstring(tr(L"不可用", L"Unavailable"))
                           : degrees(t, prefs.fahrenheit);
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
            bool present = s.metrics[Battery].value >= 0;
            stat(0, L"\xe945", tr(L"电源", L"Power source"),
                 !present                      ? tr(L"电量不可用", L"Unavailable")
                 : s.power.ACLineStatus == 255 ? tr(L"未知", L"Unknown")
                 : s.power.ACLineStatus == 1   ? tr(L"交流电", L"AC power")
                                               : tr(L"电池", L"Battery"));
            stat(1, L"\xe83f", tr(L"充电状态", L"Charge status"),
                 !present || s.power.BatteryFlag == 255 ? L"—"
                 : (s.power.BatteryFlag & 8)            ? tr(L"正在充电", L"Charging")
                 : s.power.ACLineStatus == 0            ? tr(L"放电中", L"Discharging")
                                                        : tr(L"未充电", L"Not charging"));
            stat(2, L"\xe823", tr(L"剩余时间", L"Time left"),
                 !present || s.power.BatteryLifeTime == DWORD(-1)
                     ? L"—"
                     : num(s.power.BatteryLifeTime / 60., 0, tr(L" 分钟", L" min")));
        }
    }
#include "charts.inl"
#include "details.inl"
#include "preferences.inl"
};
} // namespace
void Panel::measureOption(MEASUREITEMSTRUCT& item, const wstring& label, int dpi) {
    int width = 120;
    auto font = resources ? resources->font(13, true, false) : nullptr;
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics{};
    if (font &&
        SUCCEEDED(resources->writer->CreateTextLayout(label.data(), UINT32(label.size()), font, 1024, 32, &layout)) &&
        SUCCEEDED(layout->GetMetrics(&metrics)))
        width = std::clamp(int(std::ceil(metrics.width)) + 48, 120, 360);
    item.itemWidth = MulDiv(width, dpi, 96);
    item.itemHeight = MulDiv(32, dpi, 96);
}
bool Panel::drawOption(const DRAWITEMSTRUCT& item, const wstring& label, int dpi, bool dark, bool last) {
    if (!resources || FAILED(resources->target->BindDC(item.hDC, &item.rcItem)))
        return false;
    Painter painter{*resources, Theme(dark), resources->target.Get()};
    const auto& colors = painter.c;
    auto dc = painter.dc;
    dc->SetDpi(float(dpi), float(dpi));
    dc->BeginDraw();
    dc->Clear(ColorF(colors.popup));
    auto size = dc->GetSize();
    // Each drawing surface is clipped to one row. Continue the outline across rows.
    auto outline = RectF(.5f, item.itemID == 1 ? .5f : -8.f, size.width - .5f, size.height + (last ? -.5f : 8.f));
    dc->DrawRoundedRectangle(RoundedRect(outline, 7, 7), painter.ink(colors.track));
    bool checked = (item.itemState & ODS_CHECKED) != 0;
    if (item.itemState & ODS_SELECTED)
        painter.box(4, 2, size.width - 8, size.height - 4, 5, colors.selected);
    if (checked)
        painter.text(L"\xe73e", 8, size.height / 2, 18, 12, colors.blue, center, false, true);
    painter.text(label, 32, size.height / 2, size.width - 44, 13, colors.text, left, checked);
    return SUCCEEDED(dc->EndDraw());
}
void Panel::release() {
    resources.reset();
    __FUnloadDelayLoadedDLL2("d2d1.dll");
    __FUnloadDelayLoadedDLL2("DWrite.dll");
}
void Panel::draw(HWND hwnd, HDC dc, PanelState& state, Prefs prefs, const Snapshot& s, const DetailCache& cache,
                 unsigned visit, bool dark) {
    if (!resources) {
        resources = std::make_shared<Resources>();
        if (!resources->init()) {
            resources.reset();
            return;
        }
    }
    auto& r = *resources;
    RECT bounds{};
    GetClientRect(hwnd, &bounds);
    if (FAILED(r.target->BindDC(dc, &bounds)))
        return;
    float dpi = float(bounds.right) * 96 / panelWidth;
    r.target->SetDpi(dpi, dpi);
    r.target->BeginDraw();
    auto saved = cache.get(state.page);
    state.cached = saved && (s.view != state.page || s.visit != visit || s.paused);
    const Frame& frame = cache.display(state.page, prefs, s);
    View view{{r, Theme(dark), r.target.Get()}, state, frame, prefs, state.page};
    r.target->Clear(ColorF(view.c.bg));
    state.controls.clear();
    view.header();
    if (state.page == Settings)
        view.settings();
    else if (state.page == Dashboard)
        view.dashboard(s.history);
    else if (state.table)
        view.tablePage();
    else
        view.detailPage();
    if (FAILED(r.target->EndDraw()))
        resources.reset();
}
} // namespace trayloom
