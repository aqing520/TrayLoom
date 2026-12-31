#include "application.h"
#include "preference_actions.h"
#include <dwmapi.h>

namespace trayloom {
void Application::action(int id) {
    if ((id >= ProcessRow && id < ProcessRow + 8) || id == EndProcess) {
        processAction(id);
        return;
    }
    if (ui.selectedProcess.pid) {
        ui.selectedProcess = {};
        if (fly)
            InvalidateRect(fly, nullptr, FALSE);
    }
    if (id == None || id == Chart)
        return;
    if (id == Close) {
        close();
        return;
    }
    if (id == Gear) {
        open(Settings);
        return;
    }
    if (id == Back && !ui.table) {
        if (anchor == Closed)
            close();
        else
            open(anchor);
        return;
    }
    int value = -1;
    auto options = selectionFor(id, p, ui, cache.display(ui.page, p, s));
    if (!options.items.empty()) {
        value = choose(id, std::move(options));
        if (value < 0)
            return;
    }
    Prefs old = p;
    applyPreference(p, ui.page, id, value);
    if (id == Device && ui.page == Net)
        ui.more = 0;
    if (id == Hotkeys)
        bindKeys();
    if (id == LanguageZh || id == LanguageEn) {
        ui.error.clear();
        SetWindowTextW(fly, panelTitle());
        addTray(true);
    }
    if (id == Pin)
        ui.pinned = !ui.pinned;
    if (id == Table || id == Back) {
        ui.table = !ui.table;
        ui.tablePage = 0;
        ui.focus = None;
        ui.hover = None;
        ui.cursor = -1;
    }
    if (id == Previous)
        --ui.tablePage;
    if (id == Next)
        ++ui.tablePage;
    if (id == ToDashboard) {
        open(Dashboard);
        return;
    }
    if (id >= Visit && id < Visit + int(Count)) {
        open(Module(id - Visit));
        return;
    }
    if (id == Range) {
        ui.range = value;
        ui.cursor = -1;
        request();
    }
    if (id == More && value >= 0)
        ui.more = value;
    if (id == Advanced && ui.page == Net && !ui.table) {
        ui.showIPv6 = !ui.showIPv6;
        ui.more = 0;
        positionPanel();
    }
    if (id == Alternate) {
        ui.alternate = !ui.alternate;
        ui.cursor = -1;
        request();
    }
    if (id == Pause) {
        paused = !paused;
        ui.paused = paused;
        request();
    }
    if (id == EnergySettings && ui.page == Battery) {
        ShellExecuteW(fly, L"open", L"ms-settings:batterysaver-usagedetails", nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    if (id == LaunchDrive && p.volume == s.volume && s.disk.drive.size() >= 2 && s.disk.drive[0] >= L'A' &&
        s.disk.drive[0] <= L'Z' && s.disk.total > 0) {
        auto path = s.disk.drive.substr(0, 1) + L":\\";
        ShellExecuteW(fly, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    if (id >= Tab && id < Tab + 5) {
        ui.tab = id - Tab;
        ui.focus = None;
        ui.hover = None;
        ui.error.clear();
    }
    if (id == Tab + 4 || id == CheckUpdate || id == InstallUpdate) {
        if ((id == CheckUpdate && release.status != update::Status::Available) ||
            (id == InstallUpdate && release.status == update::Status::Available))
            beginUpdate();
        ui.updateStatus = release.status;
        ui.latest = release.tag;
    }
    if (id == Tab + 1)
        ui.logon = startup::inspect();
    if (id == Startup)
        changeStartup();
    if (p != old) {
        if (ui.page < Count)
            ++visit;
        cache.invalidate(old, p);
        ui.saved = config.save(p);
        BOOL isDark = dark();
        DwmSetWindowAttribute(fly, DWMWA_USE_IMMERSIVE_DARK_MODE, &isDark, sizeof(isDark));
        request();
        position(true);
    }
    if (fly)
        InvalidateRect(fly, nullptr, FALSE);
}

void Application::command(UINT cmd) {
    if (cmd == Quit) {
        DestroyWindow(bar);
        return;
    }
    if (cmd == ShowSettings)
        open(Settings);
    if (cmd == ShowAll)
        open(Dashboard);
    if (cmd == Suspend)
        action(Pause);
    if (cmd >= ShowModule && cmd < ShowModule + Count)
        open(Module(cmd - ShowModule));
    if (cmd == Hide) {
        hidden = !hidden;
        request();
        position(true);
    }
}
} // namespace trayloom
