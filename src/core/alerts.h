#pragma once
#include <trayloom/format.h>

namespace trayloom {
struct Threshold {
    Tick since = 0, last = 0;
    bool latched = false;
    bool crossed(Tick now, bool valid, bool exceeded) {
        if (!valid || !exceeded) {
            since = 0;
            latched = false;
            return false;
        }
        if (!since)
            since = now;
        if (latched || now - since < 10000 || (last && now - last < 300000))
            return false;
        latched = true;
        last = now;
        return true;
    }
};
class Alerts {
    std::array<Threshold, Count + 1> state{};
    wstring connection, ssid;
    IpAddresses address;
    bool tracking = false;
    Tick changed = 0, lastNetwork = 0;

  public:
    wstring evaluate(const Snapshot& s, const Prefs& p) {
        auto now = s.asOf;
        wstring msg;
        for (int n = 0; n <= Count; ++n) {
            int i = n == Count ? Battery : n;
            bool enabled = !s.paused && p.enabled(i);
            if (i == Net) {
                if (!enabled || !p.alerts[i]) {
                    tracking = false;
                    changed = 0;
                    continue;
                }
                auto current = s.net.adapter;
                const auto& name = s.net.wifi.ssid;
                if (tracking && (current != connection ||
                                 (!address.empty() && !s.net.address.empty() && address != s.net.address) ||
                                 (!ssid.empty() && !name.empty() && name != ssid)))
                    changed = now;
                if (connection != current || !tracking) {
                    address = {};
                    ssid.clear();
                }
                if (!s.net.address.empty())
                    address = s.net.address;
                if (!name.empty())
                    ssid = name;
                tracking = true;
                connection = current;
                if (changed && now - changed >= 10000 && (!lastNetwork || now - lastNetwork >= 300000)) {
                    msg = s.net.adapter.empty() ? p.tr(L"网络连接已断开", L"Network disconnected")
                                                : p.tr(L"网络连接已变化", L"Network connection changed");
                    lastNetwork = now;
                    changed = 0;
                }
                continue;
            }
            int limit = n == Count ? p.highBattery : p.alerts[i];
            double v = fraction(s, i);
            bool low = n == Battery || n == Bluetooth;
            if (state[n].crossed(now, enabled && limit && v >= 0, low ? v <= limit : v >= limit)) {
                if (!msg.empty())
                    msg += L"\n";
                msg += wstring(p.name(i)) +
                       (i == Disk      ? p.tr(L" 空间占用", L" space used")
                        : i == Sensors ? p.tr(L" 最高温度", L" peak temp")
                                       : L"") +
                       L"  " + single(s, i, p);
            }
        }
        return msg;
    }
};
} // namespace trayloom
