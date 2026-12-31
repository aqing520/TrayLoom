#include "panel_view.h"
#include <initializer_list>

namespace trayloom {
using namespace D2D1;

void PanelView::processes(int start) {
    ui.paintedRows = {};
    const bool live = !ui.cached && !ui.paused && !s.paused && !s.rankWarming && s.ranking == m && s.view == m;
    if (!live ||
        std::none_of(s.top.begin(), s.top.end(), [&](const Process& row) { return row.find(ui.selectedProcess); }))
        ui.selectedProcess = {};
    bool rates = m == Net && s.networkRank == NetworkRank::Rates;
    auto netTitle = rates ? tr(L"进程上下行 · 全机", L"Process traffic · All adapters")
                    : s.networkRank == NetworkRank::Connections
                        ? tr(L"进程 TCP 连接数 · 全机", L"TCP connections · All adapters")
                        : tr(L"网络进程", L"Network processes");
    const wchar_t* titles[] = {tr(L"进程 CPU 占用", L"Top CPU"), tr(L"进程最忙 GPU 引擎", L"Busiest GPU engine"),
                               tr(L"进程工作集", L"Working set"), netTitle,
                               tr(L"进程读写 · 含非磁盘 I/O", L"Process I/O · all sources")};
    bool previous = s.rankWarming && !s.top.empty();
    if (ui.selectedProcess.pid)
        section(L"PID " + std::to_wstring(ui.selectedProcess.pid) +
                    tr(L"   ·   × 强制结束此进程", L"   ·   × End this process"),
                float(start), 125);
    else
        section(wstring(titles[m]) + (previous ? tr(L" · 上次", L" · Last") : L""), float(start),
                previous || m == Net   ? 115.f
                : m == CPU || m == RAM ? 55.f
                                       : 90.f);
    if (s.ranking != m || s.top.empty()) {
        text(m == Net && !s.rankWarming && s.ranking == Net
                 ? (s.networkRank == NetworkRank::Unavailable ? tr(L"无法读取网络进程", L"Network data unavailable")
                    : rates                                   ? tr(L"暂无进程流量", L"No process traffic")
                            : tr(L"暂无已建立的 TCP 连接", L"No established TCP connections"))
             : m == GPU ? tr(L"暂无活跃引擎数据", L"No active GPU engines")
                        : tr(L"等待进程采样…", L"Waiting for process samples…"),
             15, start + 24.f, 292, 12, c.muted, center);
        return;
    }
    float y = float(start);
    int shown = 0;
    for (const auto& item : s.top) {
        if (++shown > prefs.rows)
            break;
        y += 22;
        int index = shown - 1;
        auto member = item.find(ui.selectedProcess);
        bool group = item.members.size() > 1;
        if (live && !item.members.empty()) {
            ui.paintedRows[index] = item.members.front().id;
            control(ProcessRow + index, member ? 37 : 12, int(y) - 11, member ? 273 : 298, 22, member != nullptr);
        }
        if (member) {
            control(EndProcess, 12, int(y) - 11, 25, 22);
            box(16, y - 9, 18, 18, 9, ui.hover == EndProcess ? 0xc42b1c : 0xdb3c36);
            line(21.5f, y - 3.5f, 28.5f, y + 3.5f, 0xffffff, 1.6f);
            line(21.5f, y + 3.5f, 28.5f, y - 3.5f, 0xffffff, 1.6f);
        } else if (auto icon = res.processIcon(item))
            dc->DrawBitmap(icon, RectF(17, y - 8, 33, y + 8));
        else
            text(L"\xe737", 17, y, 16, 13, c.muted, center, false, true);
        float width = rates ? 84.f : 156.f;
        if (group && !member) {
            float badge = item.members.size() < 100 ? 34.f : 43.f;
            width -= badge;
            text(num(double(item.members.size())), 40 + width, y, badge - 13, 11, c.muted, right);
            if (live)
                text(L"\xe70d", 40 + width + badge - 13, y, 13, 9, c.muted, center, false, true);
        }
        text(item.name, 40, y, width, 13, c.text);
        const double value = member ? member->value : item.value;
        const double upload = member ? member->upload : item.upload;
        if (rates) {
            text(L"↓ " + rate(value), 125, y, 88, 11, c.text, right, true);
            text(L"↑ " + rate(upload), 215, y, 90, 11, c.text, right, true);
            continue;
        }
        text(m == RAM    ? num(value / 1048576, 1, L" MiB")
             : m == Net  ? num(value)
             : m == Disk ? rate(value)
                         : percent(value, 1),
             199, y, 106, 13, c.text, right, true);
    }
}

void PanelView::processorDetails() {
    const auto& topology = s.topology;
    bool mapped = topology.physical && topology.logical.size() == s.cores.size();
    bool hybrid = mapped && topology.hybrid();
    wstring description = topology.physical ? num(topology.physical) + tr(L" 核 · ", L" cores · ") +
                                                  num(double(topology.logical.size())) + tr(L" 线程", L" threads")
                                            : tr(L"处理器拓扑不可用", L"Topology unavailable");
    text(description, 16, 306, 290, 13, c.text, center, true);
    if (prefs.cores && !s.cores.empty()) {
        float step = 292.f / float(s.cores.size());
        double sums[2]{};
        int counts[2]{};
        size_t peak = 0;
        int jFocus = (ui.hover >= CoreBar ? ui.hover : ui.focus) - CoreBar;
        bool hovered = jFocus >= 0 && size_t(jFocus) < s.cores.size();
        for (size_t j = 0; j < s.cores.size(); ++j) {
            float x = 15 + step * float(j), bar = std::max(.5f, step - 2.f);
            if (mapped && j + 1 < s.cores.size() && step > 9 &&
                topology.logical[j].physical != topology.logical[j + 1].physical)
                bar -= 2.f;
            float h = 24 * float(s.cores[j]) / 100;
            int group = hybrid && topology.logical[j].efficiency < topology.fast;
            if (s.cores[j] >= 0) {
                sums[group] += s.cores[j];
                ++counts[group];
                if (s.cores[j] > s.cores[peak])
                    peak = j;
            }
            ui.controls.push_back({{int(x), 318, int(x + step), 351}, int(CoreBar) + int(j)});
            box(x, 322, bar, 24, 2, hovered && size_t(jFocus) == j ? c.track : c.rule);
            if (h > 0)
                box(x, 346 - h, bar, h, std::min(2.f, h / 2), group ? c.orange : c.blue);
        }
        size_t index = hovered ? size_t(jFocus) : peak;
        wstring detail = hovered ? L"" : tr(L"最忙  ", L"Peak  ");
        if (mapped)
            detail += tr(L"核心 ", L"Core ") + num(topology.logical[index].physical) + L"  ·  ";
        detail += L"CPU " + num(double(index)) + L"   " + percent(s.cores[index], 1);
        text(detail, 15, 362, 292, 12, c.text, center);
        if (hybrid) {
            for (int i : {0, 1}) {
                float x = 18.f + 148 * i;
                box(x, 380, 8, 8, 2, i ? c.orange : c.blue);
                text(i ? tr(L"能效核", L"Efficiency") : tr(L"性能核", L"Performance"), x + 14, 384, 80, 12, c.text);
                text(percent(counts[i] ? sums[i] / counts[i] : missing, 1), x + 83, 384, 54, 12, c.text, right, true);
            }
        } else if (mapped && topology.physical < s.cores.size())
            text(tr(L"该物理核心平均占用  ", L"Physical core average  ") +
                     percent(topology.coreAverage(s.cores, index), 1),
                 15, 384, 292, 12, c.muted, center);
        else
            text(tr(L"指向柱图查看各线程占用", L"Hover over a bar to inspect a thread"), 15, 384, 292, 12, c.muted,
                 center);
    } else if (prefs.cores) {
        text(tr(L"等待核心采样…", L"Waiting for core samples…"), 15, 350, 292, 12, c.muted, center);
    }
    const float kernelY = prefs.cores ? 406.f : 328.f;
    text(tr(L"系统  ", L"Kernel ") + percent(s.kernel, 1) + tr(L"     用户  ", L"   User ") +
             percent(s.kernel < 0 ? -1 : std::max(0., s.metrics[CPU].value - s.kernel), 1),
         15, kernelY, 292, 12, c.muted, center);
    row(tr(L"均值  1 / 5 / 15 分钟", L"Avg  1 / 5 / 15 min"),
        percent(s.averages[0], 1) + L"   " + percent(s.averages[1], 1) + L"   " + percent(s.averages[2], 1),
        kernelY + 24);
}

void PanelView::gpuEngines() {
    const wchar_t* engineNames[] = {L"3D",
                                    tr(L"计算", L"Compute"),
                                    tr(L"复制", L"Copy"),
                                    tr(L"编码", L"Encode"),
                                    tr(L"解码", L"Decode"),
                                    tr(L"其他", L"Other")};
    section(tr(L"引擎占用 · 同类取最高", L"Engines · Peak per type"), 394, 85);
    for (int i = 0; i < int(Engine::Count); ++i) {
        float x = 17.f + (i % 2) * 151, y = 416.f + (i / 2) * 20;
        double load = s.engineLoad[i];
        text(engineNames[i], x, y, 57, 12, c.text);
        box(x + 58, y - 2, 30, 4, 2, c.track);
        if (load > 0)
            box(x + 58, y - 2, float(.3 * load), 4, 2, c.blue);
        text(percent(load, 1), x + 89, y, 48, 12, c.text, right, true);
    }
}

void PanelView::ipField(const wchar_t* key, const wstring& value, float y, float width) {
    text(key, 17, y, 63, 12, c.muted);
    constexpr float x = 86;
    if (value.size() < 25 && width == 219) {
        text(value.empty() ? L"—" : value, x, y, width, 12, c.text, right);
        return;
    }
    // Measure before trimming: a full IPv6 address can include a numeric scope ID.
    auto format = res.font(12, false, false);
    ComPtr<IDWriteTextLayout> layout;
    if (!format || FAILED(res.writer->CreateTextLayout(value.c_str(), UINT32(value.size()), format, 1024, 24, &layout)))
        return;
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics)))
        return;
    if (metrics.width > width - 1)
        layout->SetFontSize(12 * (width - 1) / metrics.width, {0, UINT32(value.size())});
    layout->SetTextAlignment(right);
    layout->SetMaxWidth(width);
    dc->DrawTextLayout(Point2F(x, y - 12), layout.Get(), ink(c.text));
}

void PanelView::networkDetails() {
    auto& n = s.net;
    auto label = prefs.adapter ? tr(L"接口 ", L"Interface ") + num(prefs.adapter) : tr(L"自动汇总", L"All active");
    const auto& local = n.address.v4;
    const auto& gateway = n.gateway.v4;
    const auto& dns = n.dns.v4;
    const int pages = std::max({1, int(local.size()), int(gateway.size()), int(dns.size())});
    const int page = ui.more % pages;
    button(Device, 14, 261, pages > 1 ? 216 : 294, 26,
           label + L"  ·  " + (n.adapter.empty() ? tr(L"未连接", L"Offline") : n.adapter), true);
    if (pages > 1)
        button(More, 235, 261, 73, 26, tr(L"地址  ", L"IPs  ") + num(page + 1) + L"/" + num(pages));
    auto address = [page](const std::vector<wstring>& values) -> wstring {
        int index = values.size() == 1 ? 0 : page;
        return index < int(values.size()) ? values[index] : L"—";
    };
    ipField(tr(L"本地 IPv4", L"Local IPv4"), address(local), 303);
    bool valid = prefs.publicIp && n.publicExpires > GetTickCount64();
    bool badge = valid && prefs.publicIp == IpRegion && !n.country.empty();
    if (badge) {
        box(278, 314, 27, 18, 5, c.selected);
        text(n.country, 278, 323, 27, 11, c.text, center, true);
    }
    ipField(tr(L"公网 IP", L"Public IP"),
            !prefs.publicIp ? tr(L"未启用", L"Off")
            : !valid        ? (n.publicStatus.empty() ? L"—" : n.publicStatus.get(prefs.english))
                            : n.publicIp,
            323, badge ? 185.f : 219.f);
    ipField(tr(L"延迟 / 抖动", L"RTT / jitter"),
            prefs.probe ? num(n.latency, 1, L" ms") + L" / " + num(n.jitter, 1, L" ms") : tr(L"未启用", L"Off"), 343);
    ipField(tr(L"网关", L"Gateway"), address(gateway), 363);
    ipField(L"DNS", address(dns), 383);
    ipField(tr(L"链路速率", L"Link speed"), n.link, 403);
    ipField(tr(L"物理地址", L"MAC"), n.mac, 423);
    if (!n.status.empty())
        text(n.status.get(prefs.english), 14, 443, 294, 11, c.muted, center);
    section(L"Wi-Fi", 461, 29);
    const auto& wifi = n.wifi;
    if (wifi.quality >= 0) {
        ipField(tr(L"网络名称", L"SSID"), wifi.ssid, 479);
        ipField(L"BSSID", wifi.bssid, 496);
        auto channel = wifi.channel ? num(wifi.channel) : L"—";
        ipField(tr(L"协议 / 信道", L"PHY / Ch."), (wifi.protocol.empty() ? L"—" : wifi.protocol) + L"  /  " + channel,
                513);
        text(tr(L"信号质量", L"Signal"), 17, 530, 66, 12, c.muted);
        box(86, 527, 167, 6, 3, c.track);
        if (wifi.quality > 0)
            box(86, 527, 1.67f * wifi.quality, 6, 3, c.blue);
        text(percent(wifi.quality), 257, 530, 48, 12, c.text, right, true);
    } else {
        auto message = !n.wireless    ? tr(L"当前接口未连接 Wi-Fi", L"No Wi-Fi on the selected interface")
                       : wifi.denied  ? tr(L"Windows 未授权读取 Wi-Fi 详情", L"Windows denied Wi-Fi access")
                       : n.localReady ? tr(L"系统未提供 Wi-Fi 详情", L"Wi-Fi details unavailable")
                                      : tr(L"正在读取 Wi-Fi…", L"Reading Wi-Fi…");
        text(message, 14, 480, 294, 13, c.text, center);
        if (wifi.denied)
            text(tr(L"可在 Windows 设置中检查位置权限", L"Check location access in Windows Settings"), 14, 498, 294, 11,
                 c.muted, center);
    }
}

void PanelView::diskDetails() {
    auto& d = s.disk;
    button(Device, 14, 261, 210, 26,
           (prefs.volume ? tr(L"卷读写  ", L"Volume I/O  ") : tr(L"全盘读写  /  容量  ", L"All I/O  /  Space  ")) +
               (d.drive.empty() ? tr(L"离线", L"Offline") : d.drive),
           true);
    if (!d.drive.empty())
        button(LaunchDrive, 226, 261, 82, 26, tr(L"打开卷", L"Open drive"));
    row(tr(L"已用 / 总量", L"Used / total"), gib(d.used) + L" / " + gib(d.total), 306);
    box(17, 321, 288, 6, 3, c.track);
    if (d.total > 0)
        box(17, 321, float(288 * d.used / d.total), 6, 3, c.blue);
    row(tr(L"累计读 / 写", L"Read / write totals"), gib(d.readTotal) + L" / " + gib(d.writeTotal), 346);
    text(d.model, 14, 369, 294, 12, c.muted, center);
    row(tr(L"健康 / 可靠性数据", L"Health / data"),
        wstring(d.health.empty() ? L"—" : d.health.get(prefs.english)) + d.partial.get(prefs.english) + L" / " +
            (d.reliability.empty() ? L"—" : d.reliability.get(prefs.english)),
        391);
    row(tr(L"温度 / 磨损", L"Temp / wear"), degrees(d.temperature) + L" / " + percent(d.wear), 412);
}

void PanelView::batteryDetails() {
    const auto& b = s.pack;
    if (s.noBattery()) {
        text(tr(L"未检测到电池", L"No battery detected"), 15, 72, 292, 15, c.muted, center);
        return;
    }
    overview();
    text(b.name, 14, 160, 294, 11, c.muted, center);
    chart(199);
    auto summary = [&](float x, const wchar_t* label, const wstring& value) {
        box(x, 304, 142, 55, 8, c.selected);
        text(value, x, 322, 142, 18, c.text, center, true);
        text(label, x, 344, 142, 12, c.muted, center);
    };
    summary(15, tr(L"健康度（估算）", L"Health (est.)"),
            percent(b.design > 0 && b.full > 0 ? b.full * 100 / b.design : missing, 1));
    summary(165, tr(L"循环次数", L"Cycles"), num(b.cycles));
    row(tr(L"剩余 / 满充容量", L"Left / full"), num(b.charge / 1000, 1) + L" / " + num(b.full / 1000, 1, L" Wh"), 381);
    row(tr(L"设计容量", L"Design capacity"), num(b.design / 1000, 1, L" Wh"), 405);
    if (b.temp >= 0 && b.volts >= 0)
        row(tr(L"电压 / 温度", L"Voltage / temp"), num(b.volts, 2, L" V") + L" / " + degrees(b.temp), 429);
    else if (b.temp >= 0)
        row(tr(L"温度", L"Temperature"), degrees(b.temp), 429);
    else
        row(tr(L"电压", L"Voltage"), num(b.volts, 2, L" V"), 429);
    row(tr(L"电流（估算）", L"Current (est.)"),
        num(b.volts > 0 && b.watts >= 0 ? b.watts / b.volts : missing, 2, L" A"), 453);
    button(EnergySettings, 77, 469, 168, 24, tr(L"Windows 应用耗电  ›", L"App battery usage  ›"));
}

void PanelView::sensors() {
    const auto& t = s.sensors;
    const SensorLayout layout(s, ui.more);
    if (!layout.chartTop && layout.height == 118) {
        text(tr(L"暂无可用的传感器读数", L"No sensor readings available"), 15, 72, 292, 14, c.muted, center);
        return;
    }
    if (layout.chartTop)
        section(tr(L"温度", L"Temperature"), 55, 49);
    float y = 55;
    auto temperature = [&](const wchar_t* label, double value) {
        if (!SensorLayout::valid(value))
            return;
        y += SensorLayout::rowHeight;
        text(label, 17, y, 58, 13, c.text);
        box(77, y - 3, 151, 6, 3, c.track);
        if (value > 0)
            box(77, y - 3, 151 * float(std::min(value / 100, 1.)), 6, 3, c.blue);
        text(degrees(value), 230, y, 75, 13, c.text, right, true);
    };
    temperature(L"CPU", t.cpu);
    temperature(L"GPU", layout.gpu);
    if (layout.chartTop)
        chart(layout.chartTop);
    y = layout.chartTop ? float(layout.chartTop + 84) : 26.f;
    auto group = [&](const wchar_t* title, int digits, const wchar_t* unit,
                     std::initializer_list<std::pair<const wchar_t*, double>> readings) {
        bool started = false;
        for (auto [name, value] : readings) {
            if (!SensorLayout::valid(value))
                continue;
            if (!started) {
                y += SensorLayout::groupSpacing;
                section(title, y);
                started = true;
            }
            y += SensorLayout::rowHeight;
            row(name, num(value, digits, unit), y);
        }
    };
    group(tr(L"风扇", L"Fans"), 0, L" RPM",
          {{tr(L"风扇 0", L"Fan 0"), t.fan0}, {tr(L"风扇 1", L"Fan 1"), t.fan1}, {L"GPU", s.gpuFan}});
    group(tr(L"功耗", L"Power"), 1, L" W", {{L"CPU", s.cpuWatts}, {L"GPU", s.watts}});

    const auto& extra = layout.extra;
    if (extra.rows) {
        y += SensorLayout::groupSpacing;
        auto label = tr(L"其他传感器", L"Other sensors");
        if (extra.pages > 1) {
            text(label, 17, y, 196, 12, c.muted);
            button(More, 222, int(y) - 12, 85, 24, num(extra.page + 1) + L" / " + num(extra.pages));
        } else
            section(label, y, 50);
        for (int i = 0; i < extra.rows; ++i) {
            const auto& [name, value] = t.extra[extra.first + i];
            y += SensorLayout::rowHeight;
            text(name, 17, y, 185, 13, c.text);
            text(value, 204, y, 101, 13, c.text, right, true);
        }
    }
}

void PanelView::deviceIcon(DeviceKind kind, float x, float y) {
    box(x - 16, y - 16, 32, 32, 9, c.blue, .12f);
    auto outline = [&](float w, float h, float radius) {
        dc->DrawRoundedRectangle(RoundedRect(RectF(x - w, y - h, x + w, y + h), radius, radius), ink(c.blue), 1.6f);
    };
    switch (kind) {
        case DeviceKind::Audio:
            dc->DrawEllipse(Ellipse(Point2F(x, y), 8, 8), ink(c.blue), 1.8f);
            box(x - 8, y, 16, 10, 0, c.bg);
            box(x - 8, y, 16, 10, 0, c.blue, .12f);
            for (float dx : {-9.f, 4.f})
                box(x + dx, y - 1, 5, 9, 2, c.blue);
            break;
        case DeviceKind::Mouse:
            outline(6, 9, 6);
            box(x - 1, y - 6, 2, 5, 1, c.blue);
            break;
        case DeviceKind::Keyboard:
            outline(10, 7, 2);
            for (int i = -2; i <= 2; ++i)
                for (float dy : {-4.f, -.5f})
                    box(x + i * 3.5f - 1, y + dy, 2, 2, .5f, c.blue);
            box(x - 5, y + 3, 10, 1.5f, .75f, c.blue);
            break;
        case DeviceKind::Other:
            line(x, y - 10, x, y + 10, c.blue, 1.7f);
            for (float side : {-1.f, 1.f}) {
                line(x - 6, y - 5 * side, x + 6, y + 5 * side, c.blue, 1.7f);
                line(x + 6, y + 5 * side, x, y + 10 * side, c.blue, 1.7f);
            }
            break;
    }
}

void PanelView::bluetooth() {
    const int n = int(s.devices.size());
    if (!n) {
        text(tr(L"没有已连接的蓝牙设备", L"No connected devices"), 15, 72, 292, 15, c.muted, center);
        return;
    }
    const PageSlice list(n, 5, ui.more);
    text(tr(L"已连接  ", L"Connected  ") + num(n), 17, 58, 196, 13, c.muted, left, true);
    if (list.pages > 1)
        button(More, 222, 46, 85, 24, num(list.page + 1) + L" / " + num(list.pages));
    for (int i = 0; i < list.rows; ++i) {
        const auto& d = s.devices[list.first + i];
        float y = 96.f + i * 44;
        if (i)
            line(59, y - 22, 305, y - 22, c.rule);
        deviceIcon(d.kind, 33, y);
        bool battery = d.battery >= 0 && d.battery <= 100;
        text(d.name.empty() ? tr(L"蓝牙设备", L"Bluetooth device") : d.name, 59, y, battery ? 163.f : 246.f, 13, c.text,
             left, true);
        if (battery) {
            dc->DrawRoundedRectangle(RoundedRect(RectF(230, y - 6, 254, y + 6), 3, 3), ink(c.muted), 1.3f);
            box(255, y - 2.5f, 2, 5, 1, c.muted);
            if (d.battery > 0)
                box(232, y - 4, std::max(1.f, float(d.battery * .2)), 8, 1.5f, d.battery <= 20 ? c.orange : c.blue);
            text(percent(d.battery), 259, y, 46, 13, c.text, right, true);
        }
    }
}

void PanelView::detailPage() {
    if (m == Bluetooth)
        return bluetooth();
    if (m == Sensors)
        return sensors();
    if (m == Battery)
        return batteryDetails();
    overview();
    if (m == CPU)
        text(s.cpuName, 14, 160, 294, 11, c.muted, center);
    chart(m == Net || m == Disk ? 146 : 199);
    switch (m) {
        case CPU:
            processorDetails();
            break;
        case GPU:
            button(Device, 14, 300, 294, 27,
                   (prefs.graphics ? L"GPU " + num(s.gpuIndex) : tr(L"自动", L"Auto")) + L"  ·  " +
                       (s.gpuName.empty() ? tr(L"无设备", L"No GPU") : s.gpuName),
                   true);
            row(tr(L"核心频率", L"Core clock"), num(s.mhz, 0, L" MHz"), 345);
            row(tr(L"显存容量", L"VRAM capacity"), gib(s.vramTotal), 368);
            gpuEngines();
            if (prefs.trackFps())
                fpsChart();
            break;
        case RAM: {
            double used = s.metrics[RAM].value;
            row(tr(L"物理内存占用", L"Memory pressure"),
                used < 0     ? L"—"
                : used >= 90 ? tr(L"很高", L"Very high")
                : used >= 80 ? tr(L"偏高", L"High")
                             : tr(L"正常", L"Normal"),
                307);
            box(17, 322, 288, 6, 3, c.track);
            if (used > 0)
                box(17, 322, float(2.88 * used), 6, 3, c.blue);
            row(tr(L"提交量 / 限制", L"Commit / limit"), gib(s.committed) + L" / " + gib(s.commitLimit), 345);
            row(tr(L"页面文件用量 / 容量", L"Page file used / total"), gib(s.pagefile) + L" / " + gib(s.pageLimit),
                367);
            row(tr(L"缓存 / 压缩进程", L"Cache / compression"), gib(s.cache) + L" / " + gib(s.compressed), 389);
            row(tr(L"分页 / 非分页池", L"Paged / nonpaged"), gib(s.paged) + L" / " + gib(s.nonpaged), 411);
            break;
        }
        case Net:
            networkDetails();
            break;
        case Disk:
            diskDetails();
            break;
        default:
            break;
    }
    int h = ui.height(prefs);
    if (hasRanking(m) && prefs.rows)
        processes(h - 20 - prefs.rows * 22);
}
} // namespace trayloom
