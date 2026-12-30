#pragma once
#include <windows.h>
#include <string>
#include <string_view>

namespace trayloom::startup {
enum class Status { Off, On, Legacy, Repair, Conflict, Unavailable };
enum class Result { Ok, Cancelled, Unsafe, NotAdmin, Changed, Failed, LegacyLeft };
struct State {
    Status status = Status::Off;
    std::wstring legacy;
    std::wstring target;
    bool operator==(const State&) const = default;
};
bool legacyCommand(const std::wstring& command);
State inspect();
Result change(HWND owner, const State& before, bool enable);
bool helperRequested(std::wstring_view args);
int helper(const wchar_t* args);
} // namespace trayloom::startup
