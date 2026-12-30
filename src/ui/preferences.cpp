#include "panel_view.h"
#include "version.h"

namespace trayloom {
using namespace D2D1;

void PanelView::toggle(int id, int x, int y, int w, const wchar_t* title, bool enabled) {
    control(id, x, y, w, 32);
    text(title, x + 6.f, y + 16.f, w - 46.f, 13, c.text);
    float start = float(x + w - 37);
    box(start, y + 7.f, 32, 18, 9, enabled ? c.blue : c.track);
    dc->FillEllipse(Ellipse(Point2F(start + (enabled ? 23 : 9), y + 16.f), 7, 7), ink(0xffffff));
}

void PanelView::option(int id, int y, const wstring& title, const wstring& value) {
    control(id, 11, y, 300, 32);
    text(title, 17, y + 16.f, 158, 13, c.text);
    text(value, 177, y + 16.f, 110, 13, c.text, right, true);
    text(L"\xe70d", 291, y + 16.f, 16, 10, c.muted, center, false, true);
}

void PanelView::choices(int id, int y, const wchar_t* title, std::array<const wchar_t*, 3> labels, int selected) {
    text(title, 17, y + 14.f, 78, 13, c.text);
    box(98, y - 2.f, 208, 32, 7, c.rule);
    for (int i = 0; i < 3; ++i) {
        int x = 100 + i * 68;
        if (i == selected)
            box(float(x), float(y), 68, 28, 5, c.bg);
        button(id + i, x, y, 68, 28, labels[i], false, i == selected);
    }
}

void PanelView::about() {
    using update::Status;
    text(L"TrayLoom", 11, 113, 300, 24, c.text, center, true);
    text(wstring(L"v") + update::label + L"   ·   Windows x64", 11, 144, 300, 13, c.muted, center);
    section(tr(L"软件更新", L"Updates"), 184);
    row(tr(L"最新正式版", L"Latest stable"), ui.latest.empty() ? L"—" : ui.latest, 217);
    const wchar_t* message = nullptr;
    switch (ui.updateStatus) {
        case Status::Idle:
            message = tr(L"点击下方按钮查询 GitHub 正式版", L"Check GitHub for a stable release.");
            break;
        case Status::Checking:
            message = tr(L"正在检查更新…", L"Checking for updates…");
            break;
        case Status::Current:
            message = tr(L"暂无更高版本的正式版", L"No newer stable release available.");
            break;
        case Status::Available:
            message = tr(L"发现新版本，更新后会自动重启 TrayLoom", L"TrayLoom will restart after the update.");
            break;
        case Status::Downloading:
            message = tr(L"正在下载并校验更新…", L"Downloading and verifying…");
            break;
        case Status::Ready:
            message = tr(L"正在重启 TrayLoom…", L"Restarting TrayLoom…");
            break;
        case Status::Network:
            message = tr(L"无法获取更新，请检查网络后重试", L"Check your connection and try again.");
            break;
        case Status::Invalid:
            message = tr(L"版本或文件校验失败，已取消更新", L"Verification failed. Update canceled.");
            break;
        case Status::SettingsError:
            message = tr(L"配置未保存或已更改，已暂停更新", L"Settings unsaved or changed. Update paused.");
            break;
        case Status::Permission:
            message = tr(L"无法更新，请检查目录和运行权限", L"Check folder and app permissions.");
            break;
        case Status::Failed:
            message = tr(L"更新失败，请检查文件占用或备份冲突", L"Check for locked files or an existing backup.");
            break;
        case Status::Recovery:
            message = tr(L"恢复失败，请从程序目录的 .bak 文件还原", L"Restore the .bak file in the app folder.");
            break;
    }
    if (message)
        text(message, 11, 250, 300, 12, c.muted, center);
    if (ui.updateStatus == Status::Available)
        button(InstallUpdate, 70, 310, 182, 34, tr(L"更新并重启", L"Update and restart"), true, true);
    else if (ui.updateStatus != Status::Checking && ui.updateStatus != Status::Downloading &&
             ui.updateStatus != Status::Ready && ui.updateStatus != Status::Recovery)
        button(CheckUpdate, 70, 274, 182, 34, tr(L"检查更新", L"Check for updates"), true, true);
    section(tr(L"项目信息", L"Project"), 359);
    row(tr(L"作者", L"Author"), L"Ziyang Wang", 381);
    row(tr(L"开源许可", L"License"), L"MIT", 413);
}

void PanelView::settings() {
    const wchar_t* tabs[] = {tr(L"模块", L"Modules"), tr(L"外观", L"Appearance"), tr(L"采集", L"Sampling"),
                             tr(L"提醒", L"Alerts"), tr(L"关于", L"About")};
    constexpr int widths[] = {60, 78, 66, 46, 46};
    int tabX = 13;
    for (int i = 0; i < 5; ++i) {
        int w = prefs.english ? widths[i] : 59;
        button(Tab + i, tabX, 41, w, 30, tabs[i], false, i == ui.tab);
        if (ui.tab == i)
            box(tabX + w / 2.f - 17, 69, 34, 2, 1, c.blue);
        tabX += w;
    }
    line(14, 72, 308, 72, c.rule);
    wstring note;
    if (!ui.tab) {
        text(tr(L"显示", L"Show"), 16, 92, 55, 11, c.muted);
        text(tr(L"组件", L"Widget"), 90, 92, 68, 11, c.muted, center);
        text(tr(L"刷新", L"Rate"), 158, 92, 43, 11, c.muted, center);
        text(tr(L"加宽", L"Width"), 201, 92, 42, 11, c.muted, center);
        text(tr(L"位置", L"Order"), 246, 92, 62, 11, c.muted, center);
        for (int n = 0; n < Count; ++n) {
            int i = prefs.order[n], y = 106 + n * 40;
            bool on = prefs.enabled(i);
            control(Toggle + i, 10, y, 80, 33);
            box(15, y + 9.f, 15, 15, 4, on ? c.blue : c.track);
            if (on)
                text(L"\xe73e", 15, y + 17.f, 15, 10, 0xffffff, center, false, true);
            text(prefs.name(i), 35, y + 16.f, 55, prefs.english ? 11 : 13, on ? c.text : c.muted, left, on);
            button(Style + i, 90, y, 68, 33, formatName(i, prefs.format[i], prefs.english), true);
            button(Period + i, 158, y, 43, 33,
                   prefs.intervals[i] ? num(prefs.period(i), 0, L"s") : tr(L"默认", L"Auto"));
            button(Padding + i, 201, y, 42, 33, L"+" + num(prefs.padding[i]));
            if (n)
                button(Up + n, 246, y, 31, 33, L"↑");
            if (n + 1 < Count)
                button(Down + n, 277, y, 31, 33, L"↓");
        }
        note = tr(L"点击数值展开选项，至少保留一个模块。", L"Click a value to choose. Keep one module on.");
        button(ToDashboard, 98, 457, 126, 30, tr(L"查看系统概览  ›", L"Overview  ›"));
    } else if (ui.tab == 1) {
        choices(ThemeChoice, 93, tr(L"外观", L"Appearance"),
                {tr(L"系统", L"System"), tr(L"浅色", L"Light"), tr(L"深色", L"Dark")}, prefs.theme);
        toggle(Float, 11, 138, 300, tr(L"悬浮在桌面左下角", L"Float at the bottom left"), prefs.floating);
        toggle(Join, 11, 173, 300, tr(L"单击打开系统概览", L"Open overview on click"), prefs.combined);
        toggle(Separator, 11, 208, 300, tr(L"模块分隔线", L"Module dividers"), prefs.separator);
        option(Gap, 243, tr(L"模块间距", L"Module spacing"), num(prefs.gap, 0, L" DIP"));
        toggle(HideFull, 11, 278, 300, tr(L"满电时隐藏电池", L"Hide battery when full"), prefs.hideFull);
        option(Fahrenheit, 313, tr(L"温度单位", L"Temperature unit"),
               prefs.fahrenheit ? tr(L"华氏 °F", L"Fahrenheit °F") : tr(L"摄氏 °C", L"Celsius °C"));
        toggle(Hotkeys, 11, 348, 300, tr(L"全局快捷键  Ctrl + Alt + 0–8", L"Global shortcuts  Ctrl + Alt + 0–8"),
               prefs.hotkeys);
        toggle(Startup, 11, 383, 300, tr(L"以管理员权限自启动", L"Start as administrator at sign-in"),
               ui.logon.status == startup::Status::On);
        note = ui.hotkeyError ? tr(L"部分快捷键已被其他程序占用", L"Some shortcuts are already in use")
                              : tr(L"0 打开概览，1–8 对应 CPU 至蓝牙", L"0: Overview · 1–8: CPU through Bluetooth");
        switch (ui.logon.status) {
            case startup::Status::Legacy:
                note = tr(L"已有普通启动项，点击开关迁移或关闭", L"Old sign-in entry · Click to migrate or remove");
                break;
            case startup::Status::Repair:
                note = tr(L"启动项需要修复，点击开关处理", L"Click the switch to repair or remove the task");
                break;
            case startup::Status::Conflict:
                note = tr(L"同名启动项不匹配，已保留原设置", L"Conflicting sign-in entry left unchanged");
                break;
            case startup::Status::Unavailable:
                note = tr(L"无法读取任务计划程序", L"Task Scheduler is unavailable");
                break;
            default:
                break;
        }
        text(tr(L"语言", L"Language"), 17, 464, 78, 13, c.text);
        box(98, 448, 208, 32, 7, c.rule);
        box(prefs.english ? 202.f : 100.f, 450, 102, 28, 5, c.bg);
        button(LanguageZh, 100, 450, 102, 28, L"ZH", false, !prefs.english);
        button(LanguageEn, 202, 450, 102, 28, L"EN", false, prefs.english);
    } else if (ui.tab == 2) {
        choices(Interval, 88, tr(L"默认间隔", L"Refresh"),
                {tr(L"1 秒", L"1 s"), tr(L"2 秒", L"2 s"), tr(L"5 秒", L"5 s")},
                prefs.seconds == 1   ? 0
                : prefs.seconds == 2 ? 1
                                     : 2);
        toggle(CpuSensor, 11, 126, 146, tr(L"CPU 温度", L"CPU temp"), prefs.cpuTemp);
        toggle(GpuSensor, 165, 126, 146, tr(L"GPU 温度", L"GPU temp"), prefs.gpuTemp);
        toggle(Cores, 11, 159, 300, tr(L"逻辑处理器柱图", L"Logical processor bars"), prefs.cores);
        option(Rows, 192, tr(L"进程排行", L"Top processes"),
               prefs.rows ? num(prefs.rows, 0, tr(L" 行", L" rows")) : tr(L"关闭", L"Off"));
        option(RankInterval, 225, tr(L"排行刷新", L"Process refresh"), num(prefs.rankSeconds, 0, tr(L" 秒", L" s")));
        toggle(Merge, 11, 258, 300, tr(L"合并同名进程", L"Group processes by name"), prefs.merge);
        option(Units, 291, tr(L"网络速率单位", L"Network speed unit"), prefs.bits ? L"bit/s" : L"B/s");
        toggle(Reverse, 11, 324, 300, tr(L"下载速度在上", L"Show download first"), prefs.reverse);
        toggle(Probe, 11, 357, 300, tr(L"网络详情：检测本地网关延迟", L"Network: ping the local gateway"), prefs.probe);
        option(PublicIp, 390, tr(L"公网 IP 查询", L"Public IP lookup"),
               prefs.publicIp == IpRegion ? tr(L"IP 和地区", L"IP and region")
               : prefs.publicIp == IpOnly ? tr(L"仅 IP", L"IP only")
                                          : tr(L"关闭", L"Off"));
        note = prefs.publicIp == IpRegion
                   ? tr(L"仅打开网络详情时向 Cloudflare 查询", L"Cloudflare lookup in network details only.")
               : prefs.publicIp == IpOnly
                   ? tr(L"仅打开网络详情时向 ipify 查询", L"ipify lookup in network details only.")
                   : tr(L"仅打开网络详情时才会发送所选检测请求", L"Requests run only in the network panel.");
        toggle(SaveMinutes, 11, 456, 189, tr(L"保存 24 小时分钟历史", L"Save 24 h of history"), prefs.archive);
        button(Pause, 207, 458, 100, 28, ui.paused ? tr(L"继续采样", L"Resume") : tr(L"暂停采样", L"Pause"), true);
        if (!s.archiveOK)
            note = tr(L"历史文件无法读写，请检查目录权限", L"Cannot access history. Check folder permissions.");
        else if (ui.hover == SaveMinutes || ui.focus == SaveMinutes)
            note = tr(L"仅存分钟统计，关闭时清空本地历史文件", L"Minute stats only. Turning off clears history.");
    } else if (ui.tab == 3) {
        const wchar_t* titles[] = {
            tr(L"CPU 占用 ≥", L"CPU usage ≥"),        tr(L"GPU 占用 ≥", L"GPU usage ≥"),
            tr(L"内存占用 ≥", L"Memory usage ≥"),     tr(L"网络连接变化", L"Connection changes"),
            tr(L"所选卷已用 ≥", L"Volume used ≥"),    tr(L"电池电量 ≤", L"Battery ≤"),
            tr(L"最高温度 ≥", L"Peak temperature ≥"), tr(L"蓝牙设备电量 ≤", L"Bluetooth battery ≤")};
        for (int i = 0; i < Count; ++i) {
            int v = prefs.alerts[i];
            option(Alert + i, 86 + i * 36, titles[i],
                   !v             ? tr(L"关闭", L"Off")
                   : i == Net     ? tr(L"开启", L"On")
                   : i == Sensors ? degrees(v, prefs.fahrenheit)
                                  : percent(v));
        }
        option(HighBattery, 374, tr(L"电池电量 ≥", L"Battery ≥"),
               prefs.highBattery ? percent(prefs.highBattery) : tr(L"关闭", L"Off"));
        note = tr(L"仅提醒已启用的模块，条件需持续 10 秒", L"Enabled modules only · 10 s threshold");
        text(tr(L"恢复后可再次提醒，同类间隔至少 5 分钟", L"Resets after recovery · 5 min cooldown"), 11, 469, 300, 12,
             c.muted, center);
    } else {
        about();
        note = L"github.com/aqing520/TrayLoom";
    }
    if (!ui.saved)
        note = tr(L"无法写入配置，更改仅本次有效", L"Could not save. Changes apply this session only.");
    if (!ui.error.empty())
        note = ui.error;
    text(note, 10, ui.tab == 1 ? 430.f : 441.f, 302, 12, c.muted, center);
}

void PanelView::dashboard(const std::array<History, Count>& history) {
    int y = 48;
    for (int i : prefs.order)
        if (prefs.enabled(i)) {
            control(Visit + i, 10, y, 302, 49);
            text(prefs.name(i), 15, y + 24.f, 57, prefs.english ? 11 : 14, c.text, left, true);
            const auto& h = history[i];
            bool pair = i == Net || i == Disk;
            double scale = pair ? 1 : 100;
            if (pair)
                for (unsigned j = 0; j < h.count; ++j)
                    scale = std::max({scale, h.at(j).r.value, h.at(j).r.other});
            for (int k = 0; k <= (pair ? 1 : 0); ++k) {
                float prevX = 0, prevY = 0;
                for (unsigned j = 0; j < h.count; ++j) {
                    auto pt = h.at(j);
                    double v = k ? pt.r.other : pt.r.value;
                    float x = 178 - 106 * float(s.asOf - pt.ms) / 60000;
                    if (x < 72)
                        break;
                    if (v < 0) {
                        prevX = 0;
                        continue;
                    }
                    float yy =
                        y + (pair ? 24.f : 37.f) + (k ? 1 : -1) * (pair ? 14.f : 27.f) * float(std::min(v / scale, 1.));
                    if (prevX && h.at(j - 1).ms - pt.ms <= prefs.period(i) * 1800ULL)
                        line(x, yy, prevX, prevY, k ? c.orange : c.blue, 1.8f);
                    else
                        dc->FillEllipse(Ellipse(Point2F(x, yy), 2, 2), ink(k ? c.orange : c.blue));
                    prevX = x;
                    prevY = yy;
                }
            }
            if (pair) {
                bool bits = i == Net && prefs.bits;
                text(L"↓  " + rate(s.metrics[i].value, bits), 183, y + 15.f, 104, 12, c.text, right, true);
                text(L"↑  " + rate(s.metrics[i].other, bits), 183, y + 33.f, 104, 12, c.text, right, true);
            } else
                text(single(s, i, prefs), 185, y + 24.f, 102, 17, c.text, right, true);
            text(L"›", 291, y + 23.f, 18, 18, c.muted, center);
            line(17, y + 50.f, 305, y + 50.f, c.rule);
            y += 51;
        }
    text(tr(L"过去 1 分钟", L"Last minute"), 18, y + 30.f, 137, 12, c.muted);
    button(Pause, 211, y + 16, 94, 28, ui.paused ? tr(L"继续采样", L"Resume") : tr(L"暂停采样", L"Pause"), true);
}
} // namespace trayloom
