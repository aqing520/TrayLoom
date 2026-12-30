#pragma once

namespace trayloom {
// Cached probe results can outlive a language change, even while sampling is paused.
struct Caption {
    const wchar_t* zh = L"";
    const wchar_t* en = L"";
    const wchar_t* get(bool english) const { return english ? en : zh; }
    bool empty() const { return !*zh; }
};
} // namespace trayloom
