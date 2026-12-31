#pragma once
#include "core/config.h"
#include "core/worker.h"
#include "core/detail_cache.h"
#include "ui/selection.h"
#include "ui/strip.h"
#include "ui/game_overlay.h"
#include <shellapi.h>
#include "platform/update.h"

namespace trayloom {
inline constexpr UINT trayEvent = WM_APP + 2;
inline constexpr UINT ShowSettings = 101, Hide = 102, Quit = 103, ShowAll = 104, Suspend = 105, ShowModule = 110;
inline constexpr wchar_t barClass[] = L"TrayLoom.Strip", panelClass[] = L"TrayLoom.Panel";
inline constexpr wchar_t appTitle[] = L"TrayLoom";

class Application {
    static bool systemDark();
    Config config;
    Prefs p = config.load();
    // The top-level window owns the tray icon, hotkeys and worker messages even when
    // Explorer destroys the child during a taskbar restart.
    HWND bar{}, docked{}, host{}, fly{};
    HINSTANCE instance{};
    UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    NOTIFYICONDATAW tray{};
    bool hidden = false, floating = true, osDark = systemDark(), menuOpen = false;
    int dpi = 96, flyWidth = panelWidth;
    POINT pos{};
    Module hover = Closed, anchor = Closed;
    Snapshot s;
    Taskbar task;
    Panel panel;
    GameOverlay overlay;
    Tick releasePanelAt = 0;
    PanelState ui;
    const Selection* activeOptions = nullptr;
    bool menuShaped = false;
    int dismissedOption = None;
    update::Result release;
    std::future<update::Result> pendingUpdate;
    void beginUpdate();
    void pollUpdate();
    Worker worker;
    bool paused = false, hotkeyError = false;
    DetailCache cache;
    unsigned visit = 0;

    bool dark() const { return p.theme ? p.theme == 2 : osDark; }
    Layout layout() const { return Layout(p, s.metrics[Battery].value == 100, s.noBattery(), &s); }
    int px(int dip) const { return MulDiv(dip, dpi, 96); }
    void request() { worker.update({p, ui.page, hidden, paused, ui.alternate, ui.range, visit}); }
    const wchar_t* panelTitle() const { return p.tr(L"TrayLoom · 详情", L"TrayLoom · Details"); }
    HWND stripWindow() const { return docked ? docked : bar; }

    void bindKeys();
    void addTray(bool update = false);
    void detach();
    bool attach(HWND shell);
    void drawBar(HDC print = nullptr);
    void positionPanel();
    void position(bool paint);
    void close();
    void open(Module page, bool toggle = false);
    void shapeMenu(HWND popup) const;
    int choose(int id, Selection options);
    void menu(HWND owner);
    void key(UINT key);
    LRESULT message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK dispatch(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void changeStartup();
    void processAction(int id);
    void action(int id);
    void command(UINT cmd);

  public:
    int run(HINSTANCE h);
};
} // namespace trayloom
