#pragma once
#include <trayloom/model.h>
#include <array>
#include <cmath>
#include <string>

namespace trayloom {
using std::wstring;
constexpr double GiB = 1073741824.;
inline wstring num(double v, int digits = 0, const wchar_t* suffix = L"") {
    if (v < 0 || !std::isfinite(v))
        return L"—";
    wchar_t text[64];
    swprintf_s(text, L"%.*f%s", digits, v, suffix);
    return text;
}
inline wstring percent(double x, int digits = 0) {
    return num(x, digits, L"%");
}
inline wstring gib(double x) {
    return num(x / GiB, 1, L" GiB");
}
struct Speed {
    wstring value, unit;
};
inline Speed speed(double bytes, bool bits = false) {
    if (bits)
        bytes *= 8;
    if (bytes < 0)
        return {L"—", L""};
    constexpr auto units = std::array{L"B/s", L"KB/s", L"MB/s", L"GB/s", L"TB/s"};
    constexpr auto bitUnits = std::array{L"b/s", L"Kb/s", L"Mb/s", L"Gb/s", L"Tb/s"};
    size_t i = 0;
    while (bytes >= 999.5 && i + 1 < units.size()) {
        bytes /= 1000;
        ++i;
    }
    return {num(bytes, i && bytes < 9.95 ? 1 : 0), bits ? bitUnits[i] : units[i]};
}
inline wstring rate(double x, bool bits = false) {
    auto s = speed(x, bits);
    return s.value + L" " + s.unit;
}
inline wstring degrees(double c, bool fahrenheit, bool compact = false) {
    if (c < 0)
        return L"—";
    return num(fahrenheit ? 32 + c * 1.8 : c, 0, compact ? L"°" : fahrenheit ? L" °F" : L" °C");
}

inline double fraction(const Frame& s, int i) {
    if (i == Disk)
        return s.disk.total > 0 ? 100 * s.disk.used / s.disk.total : missing;
    if (i == Net)
        return s.net.adapter.empty() ? 0 : 100;
    return s.metrics[i].value;
}
inline wstring single(const Frame& s, int i, const Prefs& p) {
    if (i == Sensors)
        return degrees(s.metrics[i].value, p.fahrenheit, true);
    if (i == Bluetooth && s.metrics[i].value < 0)
        return num(s.connected, 0, p.tr(L" 台", L""));
    return percent(fraction(s, i));
}
} // namespace trayloom
