#pragma once
#include <trayloom/model.h>
#include <deque>

namespace trayloom {
class Timeline {
    friend class Archive;
    struct Bucket {
        Point point;
        unsigned n[2]{};
        void push(Reading r) {
            auto update = [](double x, unsigned& samples, double& avg, double& lo, double& hi) {
                if (x < 0 || !std::isfinite(x))
                    return;
                if (!samples)
                    avg = lo = hi = x;
                ++samples;
                avg += (x - avg) / samples;
                lo = std::min(lo, x);
                hi = std::max(hi, x);
            };
            update(r.value, n[0], point.r.value, point.low.value, point.high.value);
            update(r.other, n[1], point.r.other, point.low.other, point.high.other);
        }
    };
    std::deque<Point> live;
    std::deque<Bucket> minutes;

  public:
    void add(Tick ms, Reading r) {
        live.push_back({ms, r});
        while (live.size() > 1024 || ms - live.front().ms > 900000)
            live.pop_front();
        if (minutes.empty() || ms / 60000 != minutes.back().point.ms / 60000)
            minutes.push_back({{ms, {}}});
        minutes.back().point.ms = ms;
        minutes.back().push(r);
        while (minutes.size() > 1441 || ms - minutes.front().point.ms > 86400000)
            minutes.pop_front();
    }
    double average(Tick now, Tick span) const {
        double total = 0;
        unsigned n = 0;
        for (auto it = live.rbegin(); it != live.rend() && now - it->ms < span; ++it)
            if (it->r.value >= 0) {
                total += it->r.value;
                ++n;
            }
        return n ? total / n : missing;
    }
    void select(Series& out, Tick now, int range) const {
        out.points.clear();
        Tick width = spans[range] * 60000ULL;
        if (range < 5) {
            for (const auto& p : live)
                if (now - p.ms <= width)
                    out.points.push_back(p);
        } else
            for (const auto& b : minutes)
                if (now - b.point.ms <= width)
                    out.points.push_back(b.point);
    }
};
} // namespace trayloom
