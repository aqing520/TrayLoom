#pragma once
#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace trayloom::update {
using Version = std::array<unsigned, 3>;
inline std::optional<Version> numbers(std::wstring_view s) {
    Version v{};
    for (size_t i = 0; i < v.size(); ++i) {
        if (i && !s.starts_with(L'.'))
            return {};
        if (i)
            s.remove_prefix(1);
        size_t n = s.find_first_not_of(L"0123456789");
        if (n == std::wstring_view::npos)
            n = s.size();
        if (!n || n > 5 || (n > 1 && s.front() == L'0'))
            return {};
        for (auto c : s.substr(0, n))
            v[i] = 10 * v[i] + (c - L'0');
        if (v[i] > 65535)
            return {};
        s.remove_prefix(n);
    }
    if (!s.empty())
        return {};
    return v;
}

inline std::wstring asset(const std::wstring& tag) {
    return L"TrayLoom-" + tag + L"-windows-x64.exe";
}
inline bool executableName(std::wstring_view name) {
    constexpr std::wstring_view canonical = L"TrayLoom.exe";
    if (name.size() == canonical.size() && !_wcsnicmp(name.data(), canonical.data(), name.size()))
        return true;
    constexpr std::wstring_view prefix = L"TrayLoom-v", suffix = L"-windows-x64.exe";
    return name.starts_with(prefix) && name.ends_with(suffix) && name.size() > prefix.size() + suffix.size() &&
           numbers(name.substr(prefix.size(), name.size() - prefix.size() - suffix.size())).has_value();
}
} // namespace trayloom::update
