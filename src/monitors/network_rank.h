#pragma once
#include <trayloom/model.h>
#include <memory>
#include <unordered_map>

namespace trayloom {
struct Traffic {
    Tick received = 0, sent = 0;
    Reading rateOver(Tick elapsed) const {
        if (!elapsed)
            return {};
        return {received * 1000. / elapsed, sent * 1000. / elapsed};
    }
    bool add(unsigned id, DWORD bytes) {
        switch (id) {
            case 10:
            case 26:
            case 42:
            case 58:
                sent += bytes;
                return true;
            case 11:
            case 27:
            case 43:
            case 59:
                received += bytes;
                return true;
            default:
                return false;
        }
    }
};
struct NetworkRows {
    NetworkRank mode = NetworkRank::Unavailable;
    std::unordered_map<DWORD, Reading> values;
};
class NetworkRanking {
    struct Trace;
    std::unique_ptr<Trace> trace;
    bool tried = false;
    Tick last = 0;

  public:
    NetworkRanking();
    ~NetworkRanking();
    NetworkRows sample(Tick now);
    void clear();
};
} // namespace trayloom
