#pragma once
#include <trayloom/network_data.h>
#include <memory>
#include <string_view>
#include <utility>

namespace trayloom {
struct PublicAddress {
    std::wstring ip, country;
};
PublicAddress parsePublicAddress(std::string_view body, int mode);

struct PublicIpCache {
    PublicAddress address;
    unsigned long long expires = 0, retry = 0;
    void complete(PublicAddress value, unsigned long long now) {
        address = std::move(value);
        if (address.ip.empty()) {
            expires = 0;
            retry = now + 60000;
        } else {
            retry = expires = now + 300000;
        }
    }
    bool valid(unsigned long long now) const { return now < expires && !address.ip.empty(); }
};

class NetworkProbe {
    struct State;
    std::unique_ptr<State> state;

  public:
    NetworkProbe();
    ~NetworkProbe();
    NetworkData read(unsigned selectedIfIndex, bool detail, bool alerts, bool testGateway, int ipMode,
                     unsigned long long now);
    void hide(bool keepPublic);
    bool pending() const;
    bool ready() const;
    void collect(NetworkData& out, unsigned long long now);
    void close();
};
} // namespace trayloom
