#include "app/preference_actions.h"
#include "core/archive.h"
#include "core/config.h"
#include "core/detail_cache.h"
#include "monitors/network.h"
#include "monitors/ranking.h"
#include "platform/process.h"
#include "monitors/network_rank.h"
#include "monitors/topology.h"
#include "platform/taskbar.h"
#include "platform/logon_task.h"
#include "platform/paths.h"
#include "platform/update.h"
#include "platform/release_name.h"
#include "ui/selection.h"
#include "ui/strip.h"
#include <trayloom/format.h>
#include <cstdio>
#include <winrt/base.h>
using namespace trayloom;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::printf("FAIL: %s line %d\n", #x, __LINE__);                                                           \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)
namespace {
int testProcesses() {
    CHECK(endProcess({GetCurrentProcessId(), 1}) == EndResult::Blocked);
    CHECK(endProcess({4, 1}) == EndResult::Blocked);
    Process group{L"demo"};
    group.add({{10, 123}, 2, 1});
    group.add({{20, 456}, 1, 5});
    CHECK(group.value == 3 && group.upload == 6);
    CHECK(!group.find({10, 124}) && group.find({20, 456}));
    auto menu = processOptions(group, Net, NetworkRank::Rates);
    CHECK(menu.current == -1 && menu.items.size() == 2 && menu.items.front().first == 1);
    CHECK(menu.items.front().second.starts_with(L"PID 20 "));
    for (auto m : {CPU, GPU, RAM, Net, Disk})
        CHECK(processOptions(group, m, NetworkRank::Connections).items.front().first == 0);

    // Only use children created by this test. Never act on an arbitrary ranked row.
    auto exe = executablePath();
    auto launch = [&]() {
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        auto args = L"\"" + exe + L"\" --ranking-child";
        if (!CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                            &pi))
            return PROCESS_INFORMATION{};
        CloseHandle(pi.hThread);
        return pi;
    };
    auto one = launch(), two = launch();
    CHECK(one.hProcess && two.hProcess);
    Prefs p;
    p.rows = 100000;
    Snapshot frame;
    Ranking ranking;
    ranking.sample(frame, p, RAM, GetTickCount64(), {});
    ProcessId target{};
    for (const auto& row : frame.top) {
        bool sibling = false;
        for (const auto& member : row.members) {
            if (member.id.pid == one.dwProcessId)
                target = member.id;
            if (member.id.pid == two.dwProcessId)
                sibling = true;
        }
        if (target.pid) {
            CHECK(sibling);
            break;
        }
    }
    CHECK(target.pid == one.dwProcessId && target.created > 0);
    CHECK(endProcess({target.pid, target.created + 1}) == EndResult::Gone);
    CHECK(WaitForSingleObject(one.hProcess, 0) == WAIT_TIMEOUT);
    CHECK(endProcess(target) == EndResult::Requested);
    CHECK(WaitForSingleObject(one.hProcess, 3000) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(two.hProcess, 0) == WAIT_TIMEOUT);
    CHECK(TerminateProcess(two.hProcess, 0));
    CHECK(WaitForSingleObject(two.hProcess, 3000) == WAIT_OBJECT_0);
    CloseHandle(one.hProcess);
    CloseHandle(two.hProcess);
    return 0;
}

int testStartup() {
    using namespace startup;
    CHECK(legacyCommand(L"\"D:\\Apps With Spaces\\TrayLoom.exe\""));
    CHECK(legacyCommand(L"\"C:\\trayloom.EXE\""));
    CHECK(!legacyCommand(L"\"D:\\Apps\\Other.exe\""));
    CHECK(!legacyCommand(L"\"D:\\Apps\\TrayLoom.exe\" --other"));
    CHECK(!legacyCommand(L"\"\\\\server\\app\\TrayLoom.exe\""));
    CHECK(!legacyCommand(L"TrayLoom.exe"));
    CHECK(!legacyCommand(L"\"C:\\start.exe\" \"D:\\app\\TrayLoom.exe\""));
    CHECK(update::executableName(L"TrayLoom.exe"));
    CHECK(update::executableName(L"trayloom.EXE"));
    CHECK(update::executableName(update::asset(L"v0.3.1")));
    CHECK(update::executableName(L"TrayLoom-v0.3.0-windows-x64.exe"));
    for (auto file : {L"TrayLoom-v0.3-windows-x64.exe", L"TrayLoom-v0.3.0-windows-x64.exe.bak", L"Other.exe",
                      L"TrayLoom-v0.3.0-preview-windows-x64.exe", L"TrayLoom-v0.3.0-windows-arm64.exe"})
        CHECK(!update::executableName(file));
    CHECK(!protectedExecutable(L""));
    CHECK(!protectedExecutable(L"C:\\Users\\Public\\TrayLoom.exe"));
    CHECK(!protectedExecutable(L"C:\\Program Files\\..\\TrayLoom.exe"));
    CHECK(!protectedExecutable(executablePath()));
    auto user = currentUser();
    CHECK(!user.sid.empty());
    CHECK(helperRequested(L"--enable-logon example"));
    CHECK(helperRequested(L"--disable-logon example"));
    CHECK(!helperRequested(L"--gpu-detail"));
    CHECK(helper(L"--enable-logon wrong-account") == int(Result::NotAdmin));
    CHECK(helper(L"--disable-logon wrong-account") == int(Result::NotAdmin));
    CHECK(helper(L"--enable-logon") == int(Result::Failed));
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    {
        ComPtr<ITaskService> scheduler;
        CHECK(
            SUCCEEDED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&scheduler))));
        VARIANT empty{};
        if (SUCCEEDED(scheduler->Connect(empty, empty, empty, empty))) {
            // Build and inspect the definition in memory. No task or Run entry is created.
            wstring path = L"C:\\Program Files\\TrayLoom\\TrayLoom.exe", target;
            wstring downloaded = L"C:\\Program Files\\TrayLoom-v0.3.0-windows-x64.exe";
            auto versioned = definition(scheduler.Get(), user.sid, downloaded);
            CHECK(versioned && matches(versioned.Get(), user.sid, target) && target == downloaded);
            auto task = definition(scheduler.Get(), user.sid, path);
            CHECK(task);
            CHECK(matches(task.Get(), user.sid, target) && target == path);
            CHECK(!matches(task.Get(), L"S-1-0-0", target));
            BSTR xml{};
            ComPtr<ITaskDefinition> restored;
            CHECK(SUCCEEDED(task->get_XmlText(&xml)) && xml);
            CHECK(SUCCEEDED(scheduler->NewTask(0, &restored)) && SUCCEEDED(restored->put_XmlText(xml)));
            SysFreeString(xml);
            CHECK(matches(restored.Get(), user.sid, target) && target == path);
            ComPtr<ITaskSettings> settings;
            VARIANT_BOOL battery{}, stop{};
            CHECK(SUCCEEDED(task->get_Settings(&settings)));
            CHECK(SUCCEEDED(settings->get_DisallowStartIfOnBatteries(&battery)) && !battery);
            CHECK(SUCCEEDED(settings->get_StopIfGoingOnBatteries(&stop)) && !stop);
            BSTR limit{};
            CHECK(SUCCEEDED(settings->get_ExecutionTimeLimit(&limit)) && limit && !wcscmp(limit, L"PT0S"));
            SysFreeString(limit);
            ComPtr<IActionCollection> actions;
            ComPtr<IAction> extra;
            CHECK(SUCCEEDED(task->get_Actions(&actions)) && SUCCEEDED(actions->Create(TASK_ACTION_EXEC, &extra)));
            CHECK(!matches(task.Get(), user.sid, target));
        } else
            puts("SKIP: Task Scheduler unavailable");
    }
    CoUninitialize();
    return 0;
}

int testUpdates() {
    using namespace update;
    CHECK(newer(L"v0.10.0", L"0.9.99", true));
    CHECK(newer(L"v1.0.0", L"0.99.99", true));
    CHECK(!newer(L"v0.2.4", L"0.3.0", false));
    CHECK(!newer(L"v0.3.0", L"0.3.0", true));
    CHECK(newer(L"v0.3.0", L"0.3.0", false));
    for (auto tag :
         {L"", L"1.2.3", L"v1.2", L"v1.2.3.4", L"v1.02.3", L"v1..3", L"v1.2.3-preview", L"v65536.0.0", L"v1.2.3/other"})
        CHECK(!newer(tag, L"0.3.0", false));

    constexpr auto digest = L"sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    CHECK(verified("abc", digest));
    CHECK(!verified("abd", digest));
    CHECK(!verified("", digest));
    CHECK(!verified("abc", L"sha256:ba78"));

    const std::string json =
        R"({"tag_name":"v99.0.1","draft":false,"prerelease":false,"assets":[{"name":"SHA256SUMS.txt"},)"
        R"({"name":"TrayLoom-v99.0.1-windows-x64.exe","size":3,)"
        R"("digest":"sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}]})";
    auto result = parse(json);
    CHECK(result.status == Status::Available && result.tag == L"v99.0.1");
    CHECK(result.size == 3 && result.digest == digest && result.bytes.empty());
    CHECK(parse(R"({"tag_name":"v0.0.0","draft":false,"prerelease":false})").status == Status::Current);
    CHECK(parse("invalid").status == Status::Invalid);
    CHECK(parse("{}").status == Status::Invalid);
    auto rejects = [&](std::string_view key, std::string_view value) {
        auto changed = json;
        changed.replace(changed.find(key), key.size(), value);
        return parse(changed).status == Status::Invalid;
    };
    CHECK(rejects("draft\":false", "draft\":true"));
    CHECK(rejects("prerelease\":false", "prerelease\":true"));
    CHECK(rejects("windows-x64.exe", "windows-arm64.exe"));
    CHECK(rejects("size\":3", "size\":0"));
    CHECK(rejects("size\":3", "size\":3.5"));
    CHECK(rejects("size\":3", "size\":16777217"));
    CHECK(rejects("digest", "missing"));
    CHECK(rejects("sha256:b", "sha256:z"));

    // The preflight must reject inconsistent payloads before any file is opened.
    result.status = Status::Ready;
    result.bytes = "ab";
    CHECK(install(result) == Status::Invalid);
    result.bytes = "abd";
    CHECK(install(result) == Status::Invalid);
    return 0;
}

int testConfig() {
    wchar_t folder[MAX_PATH]{}, filename[MAX_PATH]{};
    CHECK(GetTempPathW(MAX_PATH, folder) && GetTempFileNameW(folder, L"tlc", 0, filename));
    Config config(filename);
    auto defaults = config.load();
    CHECK(defaults.english && defaults.merge && !defaults.archive);
    CHECK(defaults.mask == 15 && !defaults.enabled(Battery));
    CHECK(defaults.enabled(Net) && defaults.format[Net] == Numeric);
    CHECK(defaults.publicIp == IpRegion && !defaults.probe);
    constexpr wchar_t saved[] = L"Modules=39\0PublicIp=0\0Style3=1\0English=0\0Merge=0\0";
    CHECK(WritePrivateProfileSectionW(L"TrayLoom", saved, filename));
    auto custom = config.load();
    CHECK(!custom.english && !custom.merge);
    CHECK(custom.enabled(Battery) && !custom.enabled(Net) && custom.publicIp == IpOff);
    CHECK(custom.format[Net] == 1);
    CHECK(WritePrivateProfileStringW(L"TrayLoom", L"PublicIp", L"1", filename));
    CHECK(config.load().publicIp == IpOnly);
    constexpr wchar_t legacy[] = L"Modules=0\0Charts=1\0Position0=99\0PublicIp=42\0Interval=9\0";
    CHECK(WritePrivateProfileSectionW(L"TrayLoom", legacy, filename));
    auto p = config.load();
    CHECK(p.mask == 15 && p.seconds == 1 && p.publicIp == IpOff);
    CHECK(p.format[CPU] == Graphic && p.format[GPU] == Graphic && p.order == Prefs{}.order);
    p.english = p.merge = false;
    p.archive = p.probe = true;
    p.theme = 2;
    p.mask = 39;
    p.cpuTemp = false;
    p.gpuTemp = true;
    p.format[GPU] = Fps;
    p.overlay = 4;
    p.format[Sensors] = Power;
    p.format[Battery] = BatteryIcon;
    p.graphics = 2;
    p.volume = 4;
    p.adapter = 17;
    p.publicIp = IpRegion;
    p.rows = 8;
    p.intervals[Net] = 10;
    std::swap(p.order[0], p.order[3]);
    CHECK(config.save(p));
    CHECK(config.load() == p);
    CHECK(Config(filename).load() == p);
    constexpr const wchar_t* obsolete[] = {L"Fahrenheit", L"Bits",   L"DownloadFirst", L"HighBattery",
                                           L"Alert0",     L"Alert1", L"Alert2",        L"Alert3",
                                           L"Alert4",     L"Alert5", L"Alert6",        L"Alert7"};
    for (auto key : obsolete)
        CHECK(WritePrivateProfileStringW(L"TrayLoom", key, L"1", filename));
    auto migrated = Config(filename).load();
    CHECK(migrated == p && config.save(migrated));
    for (auto key : obsolete) {
        wchar_t value[32]{};
        CHECK(!GetPrivateProfileStringW(L"TrayLoom", key, L"", value, 32, filename));
    }
    CHECK(Config(filename).load() == p);
    Config unavailable(L"");
    CHECK(!unavailable.save(p));
    CHECK(unavailable.load() == Prefs{});
    CHECK(!unavailable.prepareUpdate(p, false));
    CHECK(config.prepareUpdate(p, true));
    auto changed = p;
    changed.rows = 3;
    CHECK(!config.prepareUpdate(changed, true));
    CHECK(config.load() == p);
    CHECK(config.prepareUpdate(changed, false));
    CHECK(Config(filename).load() == changed);
    CHECK(DeleteFileW(filename));
    CHECK(config.prepareUpdate(Prefs{}, true));
    CHECK(GetPrivateProfileIntW(L"TrayLoom", L"Rows", 0, filename) == UINT(Prefs{}.rows));
    CHECK(DeleteFileW(filename));
    return 0;
}

int testPreferenceActions() {
    Prefs p;
    applyPreference(p, GPU, Device, 2);
    applyPreference(p, Net, Device, 17);
    applyPreference(p, Disk, Device, 4);
    CHECK(p.graphics == 2 && p.adapter == 17 && p.volume == 4);
    applyPreference(p, Settings, Interval + 2, -1);
    applyPreference(p, Settings, Period + int(Net), 10);
    CHECK(p.period(CPU) == 5 && p.period(Net) == 10);
    applyPreference(p, Settings, Down + 1, -1);
    CHECK(p.order[1] == RAM && p.order[2] == GPU);
    applyPreference(p, Settings, Up + 2, -1);
    CHECK(p.order == Prefs{}.order);
    applyPreference(p, Settings, PublicIp, IpRegion);
    applyPreference(p, Settings, LanguageEn, -1);
    applyPreference(p, Settings, Hotkeys, -1);
    CHECK(p.publicIp == IpRegion && p.english && p.hotkeys);
    p.mask = 1 << CPU;
    auto before = p;
    for (int action : {int(Up), Down + int(Count) - 1, Toggle + int(CPU), int(Startup), int(Chart)})
        applyPreference(p, Settings, action, -1);
    CHECK(p == before);
    return 0;
}

int testDetails() {
    auto mixed = describeCores({{0, 8}, {0, 8}, {1, 0}, {2, 0}});
    CHECK(mixed.physical == 3 && mixed.logical.size() == 4 && mixed.hybrid());
    CHECK(mixed.coreAverage({10, 30, 80, 20}, 1) == 20);
    CHECK(mixed.coreAverage({10, missing, 80, 20}, 0) == 10);
    CHECK(mixed.coreAverage({10, 30}, 0) == missing);
    CHECK(mixed.coreAverage({10, 30, 80, 20}, 4) == missing);
    CHECK(!describeCores({{0, 0}, {1, 0}}).hybrid());
    CHECK(describeCores({{0, 0}, {1, -1}}).logical.empty());
    Traffic bytes;
    for (auto id : {10, 26, 42, 58}) {
        CHECK(bytes.add(id, 500));
        CHECK(bytes.add(id + 1, 800));
    }
    CHECK(!bytes.add(12, 123) && bytes.sent == 2000 && bytes.received == 3200);
    CHECK(bytes.rateOver(2000).value == 1600 && bytes.rateOver(2000).other == 1000);
    CHECK(bytes.rateOver(0).value == missing);
    DetailCache cache;
    Frame frame;
    frame.view = Net;
    frame.networkRank = NetworkRank::Connections;
    frame.top = {{L"demo", 10, 0, {{{42, 1}, 10, 0}}}};
    cache.update(frame, 0);
    frame.networkRank = NetworkRank::Rates;
    frame.top.clear();
    frame.rankWarming = true;
    cache.update(frame, 0);
    CHECK(cache.get(Net)->top.empty());
    return 0;
}
int testSelections() {
    Prefs p;
    PanelState ui;
    Frame frame;
    auto menu = [&](int id) { return selectionFor(id, p, ui, frame); };
    for (int i = 0; i < Count; ++i) {
        auto styles = menu(Style + i);
        for (auto& [value, label] : styles.items)
            CHECK(validStyle(i, value) && !label.empty());
        auto periods = menu(Period + i);
        CHECK(periods.items.front().first == 0 && periods.items[1].first == minimumPeriod(i));
    }
    CHECK(!p.trackFps() && p.overlay == 1);
    CHECK(validStyle(GPU, Fps) && !validStyle(CPU, Fps));
    int normalHeight = panelHeight(GPU, p);
    const int gpuStyle = Style + int(GPU);
    CHECK(menu(gpuStyle).items.back().first == Fps && menu(gpuStyle).items.back().second == L"FPS");
    applyPreference(p, Settings, gpuStyle, Fps);
    CHECK(p.trackFps() && menu(gpuStyle).current == Fps);
    CHECK(panelHeight(GPU, p) == normalHeight + 132);
    CHECK(menu(FpsOverlay).items.size() == 5);
    for (int corner = 0; corner <= 4; ++corner) {
        applyPreference(p, Settings, FpsOverlay, corner);
        CHECK(menu(FpsOverlay).current == corner && p.trackFps());
    }
    p.toggle(GPU);
    CHECK(!p.trackFps() && panelHeight(GPU, p) == normalHeight);
    const int batteryStyle = Style + int(Battery);
    CHECK(menu(batteryStyle).current == Symbol);
    CHECK(menu(batteryStyle).items.back().second == L"Icon only");
    applyPreference(p, Settings, batteryStyle, BatteryIcon);
    CHECK(menu(batteryStyle).current == BatteryIcon);
    CHECK(wstring(formatName(Battery, BatteryIcon, false)) == L"仅图标");
    CHECK(!validStyle(Bluetooth, BatteryIcon) && displayStyle(Battery, Numeric) == Symbol);
    p.format[Bluetooth] = Graphic;
    auto bluetooth = menu(Style + int(Bluetooth));
    CHECK(bluetooth.current == Numeric && p.format[Bluetooth] == Graphic);
    for (const auto& item : bluetooth.items)
        CHECK(item.first != Graphic && item.first != Bars);
    CHECK(menu(Range).items.size() == std::size(spans));
    CHECK(menu(Range).current == defaultRange && menu(Range).items[defaultRange].second == L"30 min");
    p.english = false;
    CHECK(menu(Range).items[defaultRange].second == L"30 分钟");
    CHECK(menu(PublicIp).items.back().first == IpRegion);
    p.english = true;
    CHECK(menu(Rows).items[2].second == L"5 rows");
    ui.page = Net;
    frame.net.adapters = {{8, L"A & B"}, {23, L"Wi-Fi"}};
    p.adapter = 23;
    CHECK(menu(Device).current == 23 && menu(Device).items[2].first == 23);
    CHECK(menu(More).items.empty());
    frame.net.dns.v4 = {L"192.0.2.1", L"192.0.2.2"};
    CHECK(menu(More).items.size() == 2);
    ui.page = Disk;
    frame.disk.volumes = {3, 6};
    CHECK(menu(Device).items.back().second == L"F:");
    ui.page = GPU;
    frame.gpuNames = {L"Test GPU"};
    CHECK(menu(Device).items.back().first == 1);
    return 0;
}
int testLayout() {
    Prefs p;
    PanelState panel;
    panel.page = Net;
    CHECK(panel.height(p) == 687);
    Frame frame;
    panel.fit(frame);
    CHECK(panel.height(p) == 643);
    frame.net.wireless = true;
    frame.net.wifi.quality = 70;
    panel.fit(frame);
    CHECK(panel.height(p) == 687);
    CHECK(panelHeight(Dashboard, p) == 286);
    CHECK(panelHeight(CPU, p) == 587);
    p.cores = false;
    CHECK(panelHeight(CPU, p) == 509);
    p.cores = true;
    panel.page = Bluetooth;
    panel.fit(frame);
    CHECK(panel.height(p) == 118);
    frame.devices.resize(6);
    panel.fit(frame);
    CHECK(panel.height(p) == 303);
    panel.more = 1;
    panel.fit(frame);
    CHECK(panel.height(p) == 127);
    panel.page = Sensors;
    panel.more = 0;
    frame.sensors.cpu = 55;
    frame.gpuTemp = 66;
    frame.sensors.fan1 = 2300;
    frame.cpuWatts = 14;
    panel.fit(frame);
    CHECK(panel.height(p) == 353);
    CHECK(!SensorReadings(frame, Extra).empty() && !SensorReadings(frame, Power).empty());
    CHECK(SensorReadings(Frame{}, Extra).empty());
    Prefs sensorsOnly;
    sensorsOnly.mask = 1 << Sensors;
    sensorsOnly.format[Sensors] = Extra;
    CHECK(Layout(sensorsOnly, false, false, &frame).width > 0);
    frame.sensors.fan1 = missing;
    CHECK(!Layout(sensorsOnly, false, false, &frame).width);
    panel.page = Battery;
    frame.power.BatteryFlag = 128;
    panel.fit(frame);
    CHECK(panel.height(p) == 118);
    for (int rows : {0, 3, 5, 8}) {
        p.rows = rows;
        int extra = rows ? 27 + rows * 22 : 0;
        CHECK(panelHeight(Net, p) == 550 + extra && panelHeight(GPU, p) == 476 + extra);
        CHECK(hasRanking(Net) && hasRanking(Disk));
    }
    p.rows = 5;
    panel.page = GPU;
    CHECK(panel.height(p) == panelHeight(GPU, p));
    CHECK(Layout(p).width == 225 && Layout(p).left[Net] == 147);
    p.cpuTemp = p.gpuTemp = false;
    CHECK(Layout(p).width == 225 && !validStyle(CPU, Extra));
    CHECK(wstring(p.name(Net)) == L"Network");
    p.english = false;
    CHECK(wstring(p.name(Net)) == L"网络");
    p.english = true;
    CHECK(wstring(p.name(Net)) == L"Network" && single(Snapshot{}, Bluetooth, p) == L"0");
    p.mask = 1;
    p.toggle(0);
    CHECK(p.mask == 1);
    for (int mask = 1; mask < (1 << Count); mask++)
        for (int style = 0; style < FormatCount; ++style) {
            p.mask = mask;
            p.format.fill(style);
            std::reverse(p.order.begin(), p.order.end());
            Layout layout(p);
            CHECK(layout.hit(-1) == Closed && layout.hit(layout.width) == Closed);
            for (int x = 0; x < layout.width; x++)
                CHECK(layout.hit(x) < Count && p.enabled(layout.hit(x)));
            for (int i = 0; i < Count; i++)
                if (p.enabled(i))
                    CHECK(layout.hit(layout.left[i]) == i && layout.hit(layout.right[i] - 1) == i);
        }
    CHECK(speed(162).value == L"162" && speed(162).unit == L"B/s");
    CHECK(speed(124).value == L"124" && rate(1240000) == L"1.2 MB/s");
    CHECK(rate(999999) == L"1.0 MB/s" && percent(-1) == L"—");
    CHECK(delta({100, 100}, {120, 150}, 2000).other == 25);
    CHECK(delta({100, 100}, {0, 150}, 1000).value < 0);
    CHECK(delta({1, 1}, {1, 1}, 0).value < 0);
    return 0;
}

int testHistory() {
    CHECK(PanelState{}.range == defaultRange && Frame{}.range == defaultRange);
    CHECK(trendWindow == 1800000 && wstring(Prefs{}.rangeLabel(defaultRange)) == L"30 min");
    Trend trend;
    Series halfHour;
    for (Tick second = 0; second <= 3600; ++second)
        trend.add(second * 1000, {double(second), second % 2 ? 10. : missing});
    trend.append(halfHour.points, 3600000);
    CHECK(halfHour.count() == 181 && halfHour.at(0).r.value == 3600);
    CHECK(halfHour.at(1).r.value == 3594.5 && halfHour.at(1).r.other == 10);
    CHECK(halfHour.at(180).ms == 1809000 && halfHour.at(180).low.value == 1800);
    halfHour.points.clear();
    trend.append(halfHour.points, 3600000 + trendWindow + 1);
    CHECK(!halfHour.count());
    trend.add(5405000, {19});
    trend.add(5406000, {51});
    trend.append(halfHour.points, 5406000);
    CHECK(halfHour.count() == 1 && halfHour.at(0).r.value == 51);
    trend.add(5440000, {70});
    halfHour.points.clear();
    trend.append(halfHour.points, 5440000);
    CHECK(halfHour.at(1).r.value == 35 && !halfHour.connected(1, trendGap(1)));
    CHECK(halfHour.connected(1, trendGap(30)));
    CHECK(rate(125000) == L"125 KB/s" && rate(1500000000) == L"1.5 GB/s");
    CHECK(rate(-1) == L"—" && rate(0) == L"0 B/s");
    CHECK(degrees(0) == L"0 °C" && degrees(-1) == L"—");
    Prefs p;
    p.mask = 1 << Battery;
    p.hideFull = true;
    CHECK(Layout(p, true).hit(0) == Battery);
    CHECK(Layout(p).width == 66);
    p.format[Battery] = BatteryIcon;
    CHECK(Layout(p).width == 34 && Layout(p).hit(33) == Battery && Layout(p).hit(34) == Closed);
    Frame status;
    status.power.BatteryFlag = 255;
    CHECK(!status.noBattery());
    status.power.BatteryFlag = 128;
    CHECK(status.noBattery() && !Layout(p, false, status.noBattery()).width);
    CHECK(validStyle(Sensors, Power) && !validStyle(Disk, Power));
    p.toggle(CPU);
    CHECK(Layout(p, true).right[Battery] == 0);
    p.intervals[CPU] = 5;
    CHECK(p.period(CPU) == 5 && p.period(Bluetooth) >= 15);
    Timeline timeline;
    timeline.add(1000, {2, missing});
    timeline.add(2000, {6, 40});
    timeline.add(3000, {missing, 20});
    Series series;
    timeline.select(series, 62000, 0);
    CHECK(series.count() == 2);
    timeline.select(series, 62000, defaultRange);
    CHECK(series.count() == 1 && series.at(0).r.value == 4 && series.at(0).r.other == 30);
    CHECK(series.at(0).low.value == 2 && series.at(0).high.other == 40);
    for (unsigned n = 1; n <= 1500; ++n)
        timeline.add(n * 60000ULL, {double(n)});
    timeline.select(series, 90000000, defaultRange);
    CHECK(series.count() == 31 && series.at(30).r.value == 1470);
    timeline.select(series, 90000000, 9);
    CHECK(series.count() == 1441 && series.at(1440).r.value == 60);
    CHECK(timeline.average(90000000, 300000) == 1498);
    wchar_t folder[MAX_PATH]{}, filename[MAX_PATH]{};
    CHECK(GetTempPathW(MAX_PATH, folder) && GetTempFileNameW(folder, L"pln", 0, filename));
    std::array<Timeline, Count + 2> sources;
    std::array<Timeline*, Count + 2> streams{};
    for (unsigned i = 0; i < sources.size(); ++i)
        streams[i] = &sources[i];
    {
        Archive file(filename);
        Tick now = GetTickCount64();
        CHECK(file.update(true, now, streams));
        sources[CPU].add(now - 121000, {41});
        sources[Net].add(now - 1000, {123, 987});
        sources[Bluetooth].add(now - 1000, {85});
        sources[Count].add(now - 1000, {77});
        CHECK(file.update(true, now, streams, true));
    }
    sources = {};
    {
        Archive file(filename);
        Tick now = GetTickCount64();
        CHECK(file.update(true, now, streams));
        sources[CPU].select(series, now, defaultRange);
        CHECK(series.count() == 1 && series.restored == 1 && series.at(0).r.value == 41);
        sources[CPU].add(now - 61000, {42});
        sources[CPU].select(series, now, defaultRange);
        CHECK(series.count() == 2 && series.connected(1, trendGap(1)));
        sources[CPU].select(series, now, 6);
        CHECK(series.count() == 2 && series.at(1).r.value == 41);
        sources[Bluetooth].select(series, now, 9);
        CHECK(!series.count());
        sources[Count].select(series, now, 9);
        CHECK(series.count() == 1 && series.at(0).r.value == 77);
        sources[Net].select(series, now, 9);
        CHECK(series.count() == 1 && series.at(0).r.other == 987);
        sources[Net].select(series, now, 0);
        CHECK(series.count() == 0);
        CHECK(file.update(false, now, streams));
    }
    WIN32_FILE_ATTRIBUTE_DATA info{};
    CHECK(GetFileAttributesExW(filename, GetFileExInfoStandard, &info) && info.nFileSizeLow == 8);
    CHECK(DeleteFileW(filename));
    return 0;
}

int testDetailCache() {
    Prefs p;
    DetailCache cache;
    Frame frame;
    frame.visit = 1;
    frame.net.interfaces = {10};
    for (int i = 0; i < Count; ++i) {
        frame.view = Module(i);
        frame.metrics[i] = {double(40 + i)};
        frame.series.points = {{1000, {double(i)}}};
        frame.top = {{L"test", 3, 0, {{{1, 1}, 3, 0}}}};
        cache.update(frame, 1);
    }
    for (int i = 0; i < Count; ++i) {
        auto page = cache.get(Module(i));
        CHECK(page && page->metrics[i].value == 40 + i && page->series.at(0).r.value == i);
        CHECK(i == Net || page->net.interfaces.empty());
    }
    frame.view = CPU;
    frame.visit = 2;
    frame.metrics[CPU] = {};
    frame.rankWarming = true;
    frame.top.clear();
    cache.update(frame, 2);
    CHECK(cache.get(CPU)->top.size() == 1 && cache.get(CPU)->metrics[CPU].value == 40);
    frame.rankWarming = false;
    cache.update(frame, 2);
    CHECK(cache.get(CPU)->top.empty() && cache.get(CPU)->metrics[CPU].value < 0);
    frame.view = Battery;
    frame.paused = true;
    frame.metrics[Battery] = {};
    cache.update(frame, 2);
    CHECK(cache.get(Battery)->metrics[Battery].value == 45);
    frame.paused = false;
    frame.view = Closed;
    frame.net.interfaces = {11};
    cache.update(frame, 2);
    CHECK(!cache.get(Net));
    Prefs next = p;
    next.volume = 3;
    next.graphics = 1;
    next.adapter = 11;
    cache.invalidate(p, next);
    CHECK(!cache.get(GPU) && !cache.get(Sensors) && !cache.get(Disk) && cache.get(RAM));
    CHECK(cache.display(Net, next, frame).net.interfaces.empty());
    frame.view = Net;
    cache.update(frame, 3);
    CHECK(!cache.get(Net));
    cache.update(frame, 2);
    next.publicIp = !p.publicIp;
    next.adapter = p.adapter;
    cache.invalidate(p, next);
    CHECK(!cache.get(Net));
    return 0;
}

int testExpiryAndBattery() {
    PublicIpCache ip;
    auto a = parsePublicAddress("fl=test\r\nip=192.0.2.8\r\nloc=JP\r\n", IpRegion);
    CHECK(a.ip == L"192.0.2.8" && a.country == L"JP");
    CHECK(parsePublicAddress("loc=CN\nip=2001:db8::1", IpRegion).country == L"CN");
    CHECK(parsePublicAddress("loc=JP\nip=garbage", IpRegion).country.empty());
    CHECK(parsePublicAddress("ip=192.0.2.1\nip=192.0.2.2", IpRegion).ip.empty());
    CHECK(parsePublicAddress("192.0.2.1", IpOff).ip.empty());
    CHECK(parsePublicAddress("192.0.2.1\n", IpOnly).ip == L"192.0.2.1");
    for (auto code : {"XX", "T1", "cn", "USA", ""}) {
        auto b = parsePublicAddress(std::string("ip=192.0.2.1\nloc=") + code, IpRegion);
        CHECK(!b.ip.empty() && b.country.empty());
    }
    ip.complete(a, 1000);
    CHECK(ip.valid(300999) && !ip.valid(301000) && ip.retry == 301000);
    ip.complete({}, 301000);
    CHECK(ip.address.country.empty());
    CHECK(!ip.valid(301001) && ip.retry == 361000);
    Pack pack;
    pack.charging = true;
    pack.watts = 20;
    pack.charge = 40000;
    pack.full = 50000;
    CHECK(pack.minutes() == 30);
    pack.watts = 0;
    CHECK(pack.minutes() == missing);
    return 0;
}

int testPlacement() {
    RECT b{0, 0, 1200, 48};
    Taskbar verified{GetDesktopWindow(), b, {{400, 0, 600, 48}}};
    Taskbar unavailable{verified.shell, b, {}, true};
    CHECK(unavailable.canReuse(verified));
    CHECK(!verified.canReuse(unavailable));
    CHECK(!unavailable.canReuse(unavailable));
    unavailable.bounds.right += 1;
    CHECK(!unavailable.canReuse(verified));
    unavailable.bounds = b;
    unavailable.shell = nullptr;
    CHECK(!unavailable.canReuse(verified));
    std::vector<RECT> busy{{380, 0, 650, 48}, {1000, 0, 1200, 48}, {400, 0, 610, 48}};
    CHECK(gapX(b, busy, 300, 6) == 6);
    CHECK(gapX(b, {{0, 0, 80, 48}, {68, 0, 122, 48}, {450, 0, 800, 48}}, 300, 6) == 128);
    CHECK(gapX(b, {{0, 0, 350, 48}}, 300, 6) == -1);
    CHECK(gapX(b, busy, 340, 6) == 6);
    CHECK(gapX(b, busy, 369, 6) == -1);
    busy.push_back({0, 0, 340, 48});
    CHECK(gapX(b, busy, 340, 6) == -1);
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--ranking-child") {
        Sleep(10000);
        return 0;
    }
    winrt::init_apartment();
    int updateResult = testUpdates();
    winrt::uninit_apartment();
    if (updateResult || testProcesses() || testStartup() || testConfig() || testPreferenceActions() || testDetails() ||
        testSelections() || testLayout() || testHistory() || testDetailCache() || testExpiryAndBattery() ||
        testPlacement())
        return 1;
    puts("PASS: update policy and integrity, logon task policy, settings migration, preference actions, 255 masks, "
         "widget modes, units, deltas, 24h "
         "history, detail "
         "cache, IP expiry, "
         "battery and left placement");
}
