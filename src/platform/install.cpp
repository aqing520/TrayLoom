#include "update.h"
#include "version.h"
#include "logon_task.h"
#include "paths.h"
#include <winver.h>
#include <vector>

namespace trayloom::update {
using namespace std;
namespace {
bool matchesVersion(const wstring& path, const wstring& tag) {
    DWORD ignored{};
    auto size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size || size > 1024 * 1024)
        return false;
    vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()))
        return false;
    auto matches = [&](const wchar_t* key, const wstring& expected) {
        void* raw{};
        UINT count{};
        return VerQueryValueW(data.data(), key, &raw, &count) && count == expected.size() + 1 &&
               wstring_view(static_cast<wchar_t*>(raw), count - 1) == expected;
    };
    return matches(L"\\StringFileInfo\\040904B0\\ProductName", L"TrayLoom") &&
           matches(L"\\StringFileInfo\\040904B0\\ProductVersion", tag.substr(1));
}

bool launch(const wstring& path) {
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    const auto pid = to_wstring(GetCurrentProcessId());
    auto name = L"Local\\TrayLoom.Update." + pid;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, name.c_str());
    if (!ready)
        return false;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(ready);
        return false;
    }
    auto command = L"\"" + path + L"\" --updated " + pid;
    auto dir = path.substr(0, path.rfind(L'\\') + 1);
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) {
        CloseHandle(ready);
        return false;
    }
    CloseHandle(pi.hThread);
    // The loader can fail even after CreateProcess succeeds. Wait for wWinMain.
    HANDLE handles[] = {pi.hProcess, ready};
    auto wait = WaitForMultipleObjects(2, handles, FALSE, 10000);
    if (wait != WAIT_OBJECT_0 + 1 && wait != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    CloseHandle(ready);
    CloseHandle(pi.hProcess);
    return wait == WAIT_OBJECT_0 + 1;
}
} // namespace

Status install(const Result& r) {
    if (r.status != Status::Ready || !newer(r.tag, version, TRAYLOOM_STABLE) || r.bytes.size() != r.size ||
        !verified(r.bytes, r.digest))
        return Status::Invalid;
    auto path = executablePath();
    auto user = startup::currentUser();
    if (path.empty() || user.sid.empty() || (user.elevated && !protectedExecutable(path)))
        return Status::Permission;

    // Keep all moves on the same volume. Never overwrite an existing backup or staging file.
    auto tmp = path + L"." + to_wstring(GetCurrentProcessId()) + L".new";
    auto old = path + L"." + label + L"." + to_wstring(GetTickCount64()) + L".bak";
    HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return Status::Permission;
    DWORD written{};
    bool ok = WriteFile(file, r.bytes.data(), DWORD(r.size), &written, nullptr) && written == r.size &&
              FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok || !matchesVersion(tmp, r.tag)) {
        DeleteFileW(tmp.c_str());
        return ok ? Status::Invalid : Status::Failed;
    }
    if (!MoveFileW(path.c_str(), old.c_str())) {
        DeleteFileW(tmp.c_str());
        return Status::Failed;
    }
    bool placed = MoveFileW(tmp.c_str(), path.c_str()) != FALSE;
    if (placed && (!user.elevated || protectedExecutable(path)) && launch(path))
        return Status::Ready;
    if (placed)
        MoveFileW(path.c_str(), tmp.c_str());
    bool restored = MoveFileW(old.c_str(), path.c_str()) != FALSE;
    DeleteFileW(tmp.c_str());
    return restored ? Status::Failed : Status::Recovery;
}
} // namespace trayloom::update
