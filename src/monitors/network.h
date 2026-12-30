#pragma once
#include <trayloom/network.h>
#include <memory>
#include <utility>

namespace trayloom {
struct PublicIpCache {
    std::wstring ip;
    unsigned long long expires = 0, retry = 0;
    void complete(std::wstring value, unsigned long long now) {
        if (value.empty()) {
            retry = now + 60000;
        } else {
            ip = std::move(value);
            retry = expires = now + 300000;
        }
    }
    bool valid(unsigned long long now) const { return now < expires && !ip.empty(); }
};

class NetworkProbe {
    struct State;
    std::unique_ptr<State> state;

  public:
    NetworkProbe();
    ~NetworkProbe();
    NetworkData read(unsigned selectedIfIndex, bool detail, bool alerts, bool testGateway, bool lookupPublicIp,
                     unsigned long long now);
    void hide(bool keepPublic);
    bool pending() const;
    bool ready() const;
    void collect(NetworkData& out, unsigned long long now);
    void close();
};
} // namespace trayloom
