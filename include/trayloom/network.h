#pragma once
#include <trayloom/caption.h>
#include <string>
#include <vector>

namespace trayloom {
struct IpAddresses {
    std::vector<std::wstring> v4, v6;
    bool empty() const { return v4.empty() && v6.empty(); }
    bool operator==(const IpAddresses&) const = default;
};

struct WifiInfo {
    std::wstring ssid, bssid, protocol;
    int quality = -1;
    unsigned channel = 0;
    bool denied = false;
};

struct NetworkData {
    std::vector<unsigned> ids;
    std::vector<unsigned long long> interfaces;
    std::wstring adapter, mac, link, publicIp;
    WifiInfo wifi;
    bool wireless = false, localReady = false;
    unsigned long long publicExpires = 0;
    Caption status, publicStatus;
    IpAddresses address, gateway, dns;
    double down = -1, up = -1, latency = -1, jitter = -1;
    unsigned long long probeTime = 0;
};
} // namespace trayloom
