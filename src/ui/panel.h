#pragma once
#include "action.h"
#include "platform/update.h"
#include "platform/startup.h"
#include <trayloom/model.h>
#include <bit>
#include <memory>

namespace trayloom {
class DetailCache;
constexpr int panelWidth = 322;
constexpr int ipv6Height = 3 * 22;
inline int panelHeight(Module m, const Prefs& p, bool showIPv6 = false) {
    constexpr int height[] = {481, 500, 457, 628, 466, 562, 508, 466};
    if (m == Settings)
        return 501;
    if (m == Dashboard)
        return 116 + std::popcount(unsigned(p.mask)) * 51;
    if (m >= Count)
        return 0;
    int extra = m == Net && showIPv6 ? ipv6Height : 0;
    return height[m] + extra + (hasRanking(m) && p.rows ? 27 + p.rows * 22 : 0);
}
inline const wchar_t* formatName(int i, int style, bool english) {
    if (english) {
        constexpr const wchar_t* extra[] = {L"",     L"VRAM",      L"Used GiB", L"Link",
                                            L"Free", L"Time left", L"Fan",      L"Count"};
        constexpr const wchar_t* labels[] = {L"Value", L"Line", L"Bars", L"Icon", L"", L"Ring", L"Label"};
        return style == Extra                                ? extra[i]
               : style == Symbol && i == Battery             ? L"Icon + %"
               : style == Numeric && (i == Net || i == Disk) ? L"Speed"
                                                             : labels[style];
    }
    constexpr const wchar_t* extra[] = {L"", L"显存", L"已用 GiB", L"链路", L"剩余空间", L"续航", L"风扇", L"连接数"};
    constexpr const wchar_t* labels[] = {L"数字", L"数字＋线", L"数字＋柱", L"图标", L"", L"圆环", L"标签"};
    return style == Extra                                ? extra[i]
           : style == Symbol && i == Battery             ? L"图标＋%"
           : style == Numeric && (i == Net || i == Disk) ? L"速率"
                                                         : labels[style];
}
struct Control {
    RECT box;
    int action;
};
struct PanelState {
    Module page = Closed;
    int tab = 0, range = 0, more = 0;
    startup::State logon;
    update::Status updateStatus = update::Status::Idle;
    wstring latest;
    ProcessId selectedProcess, pressedProcess;
    std::array<ProcessId, 8> paintedRows{};
    int pressedRow = None;
    bool alternate = false, hotkeyError = false, paused = false;
    wstring error;
    bool compactNet = false, cached = false, pinned = false, table = false, saved = true, showIPv6 = false;
    int height(const Prefs& prefs) const {
        return panelHeight(page, prefs, showIPv6) - (page == Net && compactNet ? 44 : 0);
    }
    int focus = None, hover = None, cursor = -1, tablePage = 0;
    std::vector<Control> controls;
    int hit(POINT p) const {
        for (auto& c : controls)
            if (PtInRect(&c.box, p))
                return c.action;
        return None;
    }
};
struct Panel {
    struct Resources;
    std::shared_ptr<Resources> resources;
    void release();
    void measureOption(MEASUREITEMSTRUCT& item, const wstring& label, int dpi);
    bool drawOption(const DRAWITEMSTRUCT& item, const wstring& label, int dpi, bool dark, bool last);
    void draw(HWND hwnd, HDC dc, PanelState& state, Prefs prefs, const Snapshot& s, const DetailCache& cache,
              unsigned visit, bool dark);
};
} // namespace trayloom
