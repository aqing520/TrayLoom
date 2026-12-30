#pragma once
#include <windows.h>
#include <string>

namespace trayloom {
std::wstring executablePath();
bool protectedExecutable(const std::wstring& path);
std::wstring dataPath(const wchar_t* filename);

// Use the filtered token for user data, even when the monitor runs elevated.
class UserFileAccess {
    bool impersonating = false;
    bool ready = false;

  public:
    UserFileAccess();
    ~UserFileAccess();
    UserFileAccess(const UserFileAccess&) = delete;
    UserFileAccess& operator=(const UserFileAccess&) = delete;
    explicit operator bool() const { return ready; }
};
} // namespace trayloom
