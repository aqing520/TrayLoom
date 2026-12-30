#include "panel_view.h"
#include "core/detail_cache.h"
#include <delayimp.h>

namespace trayloom {
using namespace D2D1;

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
    PanelView view{{r, Theme(dark), r.target.Get()}, state, frame, prefs, state.page};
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
