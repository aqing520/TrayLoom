#include "panel_view.h"
#include <span>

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
    if (m == Net && s.networkRank == NetworkRank::Connections)
        text(tr(L"速率统计不可用，按已建立的 TCP 连接数排序", L"Rates unavailable · Ranked by TCP connections"), 12,
             start - 18.f, 298, 11, c.muted, center);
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
            text(L"↓ " + rate(value, prefs.bits), 125, y, 88, 11, c.text, right, true);
            text(L"↑ " + rate(upload, prefs.bits), 215, y, 90, 11, c.text, right, true);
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
    } else {
        text(prefs.cores ? tr(L"等待核心采样…", L"Waiting for core samples…")
                         : tr(L"逻辑处理器柱图已关闭", L"Processor bars are off"),
             15, 350, 292, 12, c.muted, center);
    }
    text(tr(L"系统  ", L"Kernel ") + percent(s.kernel, 1) + tr(L"     用户  ", L"   User ") +
             percent(s.kernel < 0 ? -1 : std::max(0., s.metrics[CPU].value - s.kernel), 1),
         15, 406, 292, 12, c.muted, center);
    row(tr(L"均值  1 / 5 / 15 分钟", L"Avg  1 / 5 / 15 min"),
        percent(s.averages[0], 1) + L"   " + percent(s.averages[1], 1) + L"   " + percent(s.averages[2], 1), 430);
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
    button(Device, 14, 261, 294, 26, label + L"  ·  " + (n.adapter.empty() ? tr(L"未连接", L"Offline") : n.adapter),
           true);
    ipField(tr(L"链路速率", L"Link speed"), n.link, 306);
    struct AddressRow {
        const wchar_t* key;
        const std::vector<wstring>& values;
    };
    const AddressRow rows[] = {{tr(L"本地 IPv4", L"Local IPv4"), n.address.v4},
                               {tr(L"网关", L"Gateway"), n.gateway.v4},
                               {L"DNS", n.dns.v4},
                               {tr(L"本地 IPv6", L"Local IPv6"), n.address.v6},
                               {tr(L"网关 IPv6", L"Gateway v6"), n.gateway.v6},
                               {L"DNS IPv6", n.dns.v6}};
    auto visible = std::span(rows).first(ui.showIPv6 ? 6 : 3);
    int pages = 1;
    for (auto& entry : visible)
        pages = std::max(pages, int(entry.values.size()));
    int page = ui.more % pages;
    float y = 328;
    for (auto& [key, values] : visible) {
        int index = values.size() == 1 ? 0 : page;
        ipField(key, index < int(values.size()) ? values[index] : L"—", y);
        y += 22;
    }
    ipField(tr(L"物理地址", L"MAC"), n.mac, y);
    bool valid = prefs.publicIp && n.publicExpires > GetTickCount64();
    bool hidePublicV6 = !ui.showIPv6 && n.publicIp.find(L':') != wstring::npos;
    bool badge = valid && prefs.publicIp == IpRegion && !n.country.empty();
    if (badge) {
        box(278, y + 13, 27, 18, 5, c.selected);
        text(n.country, 278, y + 22, 27, 11, c.text, center, true);
    }
    ipField(tr(L"公网 IP", L"Public IP"),
            !prefs.publicIp ? tr(L"未启用", L"Off")
            : !valid        ? (n.publicStatus.empty() ? L"—" : n.publicStatus.get(prefs.english))
            : hidePublicV6  ? tr(L"IPv6 · 见高级信息", L"IPv6 · See Advanced")
                            : n.publicIp,
            y + 22, badge ? 185.f : 219.f);
    ipField(tr(L"延迟 / 抖动", L"RTT / jitter"),
            prefs.probe ? num(n.latency, 1, L" ms") + L" / " + num(n.jitter, 1, L" ms") : tr(L"未启用", L"Off"),
            y + 44);
    if (!n.status.empty())
        text(n.status.get(prefs.english), 14, y + 65, 294, 11, c.muted, center);
    section(L"Wi-Fi", y + 89, 29);
    const auto& wifi = n.wifi;
    if (wifi.quality >= 0) {
        ipField(tr(L"网络名称", L"SSID"), wifi.ssid, y + 112);
        ipField(L"BSSID", wifi.bssid, y + 134);
        auto channel = wifi.channel ? num(wifi.channel) : L"—";
        ipField(tr(L"协议 / 信道", L"PHY / Ch."), (wifi.protocol.empty() ? L"—" : wifi.protocol) + L"  /  " + channel,
                y + 156);
        text(tr(L"信号质量", L"Signal"), 17, y + 178, 66, 12, c.muted);
        box(86, y + 175, 167, 6, 3, c.track);
        if (wifi.quality > 0)
            box(86, y + 175, 1.67f * wifi.quality, 6, 3, c.blue);
        text(percent(wifi.quality), 257, y + 178, 48, 12, c.text, right, true);
    } else {
        auto message = !n.wireless    ? tr(L"当前接口未连接 Wi-Fi", L"No Wi-Fi on the selected interface")
                       : wifi.denied  ? tr(L"Windows 未授权读取 Wi-Fi 详情", L"Windows denied Wi-Fi access")
                       : n.localReady ? tr(L"系统未提供 Wi-Fi 详情", L"Wi-Fi details unavailable")
                                      : tr(L"正在读取 Wi-Fi…", L"Reading Wi-Fi…");
        text(message, 14, y + 114, 294, 13, c.text, center);
        if (wifi.denied)
            text(tr(L"可在 Windows 设置中检查位置权限", L"Check location access in Windows Settings"), 14, y + 136, 294,
                 11, c.muted, center);
    }
    int footer = ui.height(prefs) - 32;
    if (pages > 1)
        button(More, 12, footer, 90, 25, tr(L"地址  ", L"IPs  ") + num(page + 1) + L"/" + num(pages));
    control(Advanced, 220, footer, 92, 25, ui.showIPv6);
    text(tr(L"高级信息", L"Advanced"), 222, footer + 12.5f, 69, 12, c.text, center);
    text(ui.showIPv6 ? L"\xe70d" : L"\xe70e", 291, footer + 12.5f, 16, 10, c.text, center, false, true);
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
    row(tr(L"温度 / 磨损", L"Temp / wear"), degrees(d.temperature, prefs.fahrenheit) + L" / " + percent(d.wear), 412);
}

void PanelView::batteryDetails() {
    auto& b = s.pack;
    row(tr(L"剩余 / 满充容量", L"Left / full"), num(b.charge / 1000, 1) + L" / " + num(b.full / 1000, 1, L" Wh"), 308);
    row(tr(L"设计容量", L"Design capacity"), num(b.design / 1000, 1, L" Wh"), 332);
    row(tr(L"健康度（估算）", L"Health (est.)"), percent(b.design > 0 && b.full > 0 ? b.full * 100 / b.design : -1, 1),
        356);
    row(tr(L"循环次数", L"Cycles"), num(b.cycles), 380);
    row(tr(L"预计充满（估算）", L"Time to full (est.)"), num(b.minutes(), 0, tr(L" 分钟", L" min")), 404);
    section(tr(L"电池端读数", L"Battery"), 431, 44);
    row(tr(L"电压 / 温度", L"Voltage / temp"), num(b.volts, 2, L" V") + L" / " + degrees(b.temp, prefs.fahrenheit),
        455);
    row(b.charging      ? tr(L"充电功率", L"Charge power")
        : b.discharging ? tr(L"放电功率", L"Discharge power")
                        : tr(L"电池功率", L"Battery power"),
        num(b.watts, 2, L" W"), 479);
    row(tr(L"电流（估算）", L"Current (est.)"), num(b.volts > 0 && b.watts >= 0 ? b.watts / b.volts : -1, 2, L" A"),
        503);
    button(EnergySettings, 13, 530, 147, 25, tr(L"Windows 应用耗电  ›", L"App battery usage  ›"));
}

void PanelView::sensors() {
    auto& t = s.sensors;
    row(tr(L"风扇 0 / 1", L"Fan 0 / 1"), num(t.fan0) + L" / " + num(t.fan1, 0, L" RPM"), 307);
    row(tr(L"GPU 风扇", L"GPU fan"), num(s.gpuFan, 0, L" RPM"), 330);
    row(tr(L"CPU 0 / GPU 功率", L"CPU 0 / GPU power"), num(s.cpuWatts, 1, L" W") + L" / " + num(s.watts, 1, L" W"),
        353);
    row(tr(L"电池电压 / 温度", L"Battery V / temp"),
        num(s.pack.volts, 2, L" V") + L" / " + degrees(s.pack.temp, prefs.fahrenheit), 376);
    if (t.extra.empty()) {
        text(tr(L"CPU 功率来自 RAPL 封装计量器", L"CPU power uses the RAPL package meter"), 15, 416, 292, 12, c.muted,
             center);
        text(tr(L"未上报的读数显示为 —", L"Missing readings appear as —"), 15, 442, 292, 12, c.muted, center);
    } else {
        int n = int(t.extra.size());
        int first = (ui.more % ((n + 2) / 3)) * 3;
        for (int i = first; i < std::min(first + 3, n); ++i)
            row(t.extra[i].first, t.extra[i].second, 400.f + (i - first) * 23);
        if (n > 3)
            button(More, 14, 474, 84, 25, num(first / 3 + 1) + L" / " + num((n + 2) / 3));
    }
}

void PanelView::bluetooth() {
    int n = int(s.devices.size());
    if (!n) {
        text(tr(L"Windows 未报告蓝牙设备", L"No Bluetooth devices reported"), 15, 335, 292, 14, c.text, center, true);
        text(tr(L"仅读取系统记录，不主动扫描或连接设备", L"System records only. No scanning or pairing."), 15, 363, 292,
             12, c.muted, center);
        return;
    }
    int first = (ui.more % ((n + 4) / 5)) * 5;
    for (int i = first; i < std::min(n, first + 5); ++i) {
        auto& d = s.devices[i];
        float y = 309.f + (i - first) * 23;
        text(d.name.empty() ? tr(L"蓝牙设备", L"Bluetooth device") : d.name, 16, y, 160, 13, c.text);
        text(d.connected ? tr(L"已连接", L"Connected") : tr(L"已配对", L"Paired"), 178, y, 67, 12, c.muted, center);
        text(d.connected ? percent(d.battery) : L"—", 245, y, 60, 13, c.text, right, true);
    }
    if (n > 5)
        button(More, 14, 432, 84, 25, num(first / 5 + 1) + L" / " + num((n + 4) / 5));
}

void PanelView::detailPage() {
    overview();
    if (m == CPU)
        text(s.cpuName, 14, 160, 294, 11, c.muted, center);
    if (m == Battery)
        text(s.pack.name, 14, 160, 294, 11, c.muted, center);
    if (m == Sensors)
        text((s.sensors.source.empty() ? s.sensors.status : s.sensors.source).get(prefs.english), 14, 160, 294, 11,
             c.muted, center);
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
        case Battery:
            batteryDetails();
            break;
        case Sensors:
            sensors();
            break;
        case Bluetooth:
            bluetooth();
            break;
        default:
            break;
    }
    int h = ui.height(prefs);
    if (hasRanking(m) && prefs.rows)
        processes(h - 47 - prefs.rows * 22);
    button(Table, m == Battery ? 188 : 104, h - 32, 114, 25, tr(L"采样数据  ›", L"Samples  ›"));
}
} // namespace trayloom
