#include "startup.h"
#include "logon_task.h"
#include "paths.h"
#include <shellapi.h>

namespace trayloom::startup {
using std::wstring;
namespace {
constexpr auto runKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr auto enableArg = L"--enable-logon ";
constexpr auto disableArg = L"--disable-logon ";

bool legacyEntry(wstring& value) {
    wstring buf(32768, L'\0');
    DWORD bytes = DWORD(buf.size() * sizeof(wchar_t));
    auto result =
        RegGetValueW(HKEY_CURRENT_USER, runKey, L"TrayLoom", RRF_RT_REG_SZ | RRF_NOEXPAND, nullptr, buf.data(), &bytes);
    if (result == ERROR_FILE_NOT_FOUND)
        return true;
    if (result != ERROR_SUCCESS || bytes < sizeof(wchar_t) || bytes % sizeof(wchar_t))
        return false;
    buf.resize(bytes / sizeof(wchar_t) - 1);
    if (!legacyCommand(buf))
        return false;
    value = std::move(buf);
    return true;
}

Result request(HWND owner, bool enable) {
    auto exe = executablePath();
    if (!protectedExecutable(exe))
        return Result::Unsafe;
    auto user = currentUser();
    if (!user.canElevate)
        return Result::NotAdmin;
    if (user.elevated)
        return writeTask(enable, user.sid);
    auto args = (enable ? enableArg : disableArg) + user.sid;
    SHELLEXECUTEINFOW launch{sizeof(launch)};
    launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    launch.hwnd = owner;
    launch.lpVerb = L"runas";
    launch.lpFile = exe.c_str();
    launch.lpParameters = args.c_str();
    launch.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&launch))
        return GetLastError() == ERROR_CANCELLED ? Result::Cancelled : Result::Failed;
    if (!launch.hProcess)
        return Result::Failed;
    DWORD code{};
    bool done =
        WaitForSingleObject(launch.hProcess, 15000) == WAIT_OBJECT_0 && GetExitCodeProcess(launch.hProcess, &code);
    CloseHandle(launch.hProcess);
    return done && code <= DWORD(Result::LegacyLeft) ? Result(code) : Result::Failed;
}
} // namespace

bool legacyCommand(const wstring& command) {
    // Accept only the exact quoted absolute path format written by older TrayLoom builds.
    if (command.size() < 6 || command.front() != L'"' || command.back() != L'"' || command[2] != L':' ||
        command[3] != L'\\' ||
        !((command[1] >= L'A' && command[1] <= L'Z') || (command[1] >= L'a' && command[1] <= L'z')))
        return false;
    auto path = command.substr(1, command.size() - 2);
    return path.find_first_of(L"\"/:\r\n", 2) == wstring::npos && path.find(L'\0') == wstring::npos &&
           !_wcsicmp(path.c_str() + path.rfind(L'\\') + 1, L"TrayLoom.exe");
}

State inspect() {
    State state = readTask();
    if (!legacyEntry(state.legacy))
        state.status = Status::Conflict;
    else if (!state.legacy.empty()) {
        if (state.status == Status::Off)
            state.status = Status::Legacy;
        else if (state.status == Status::On)
            state.status = Status::Repair;
    }
    return state;
}

Result change(HWND owner, const State& before, bool enable) {
    if (before.status == Status::Conflict || before.status == Status::Unavailable || inspect() != before)
        return Result::Changed;
    if (enable || !before.target.empty()) {
        auto result = request(owner, enable);
        if (result != Result::Ok)
            return result;
        if (readTask().status != (enable ? Status::On : Status::Off))
            return Result::Failed;
    }
    if (!before.legacy.empty()) {
        wstring current;
        if (!legacyEntry(current) || current != before.legacy ||
            RegDeleteKeyValueW(HKEY_CURRENT_USER, runKey, L"TrayLoom") != ERROR_SUCCESS)
            return Result::LegacyLeft;
    }
    return Result::Ok;
}

bool helperRequested(std::wstring_view args) {
    return args.starts_with(enableArg) || args.starts_with(disableArg);
}

int helper(const wchar_t* args) {
    wstring arg(args);
    bool enable = arg.starts_with(enableArg);
    if (!enable && !arg.starts_with(disableArg))
        return int(Result::Failed);
    return int(writeTask(enable, arg.substr(wcslen(enable ? enableArg : disableArg))));
}
} // namespace trayloom::startup
