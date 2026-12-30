#pragma once
#include <trayloom/model.h>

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
    wstring evaluate(const Snapshot& s, const Prefs& p);
};
} // namespace trayloom
