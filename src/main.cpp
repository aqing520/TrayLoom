#include "app/application.h"
#include "monitors/gpu.h"
#include "platform/startup.h"
#include <objbase.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) {
    if (args && !wcscmp(args, L"--gpu-detail"))
        return trayloom::gpuHost();
    if (args && trayloom::startup::helperRequested(args)) {
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
            return int(trayloom::startup::Result::Failed);
        int result = trayloom::startup::helper(args);
        CoUninitialize();
        return result;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // During an update the old instance still owns the mutex while it saves history.
    bool restarting = args && !wcsncmp(args, L"--updated ", 10);
    if (restarting) {
        std::wstring pid(args + 10);
        if (pid.empty() || pid.size() > 10 || pid.find_first_not_of(L"0123456789") != pid.npos)
            return 1;
        auto name = L"Local\\TrayLoom.Update." + pid;
        auto ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, name.c_str());
        if (!ready)
            return 1;
        BOOL signaled = SetEvent(ready);
        CloseHandle(ready);
        if (!signaled)
            return 1;
    }
    HANDLE mutex{};
    for (int attempt = 0;; ++attempt) {
        mutex = CreateMutexW(nullptr, FALSE, L"Local\\TrayLoom.Strip.1");
        if (!mutex)
            return 1;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            break;
        if (restarting && attempt < 300) {
            CloseHandle(mutex);
            Sleep(100);
            continue;
        }
        if (auto hwnd = FindWindowW(trayloom::barClass, nullptr))
            PostMessageW(hwnd, WM_COMMAND, trayloom::ShowSettings, 0);
        CloseHandle(mutex);
        return 0;
    }
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int result = trayloom::Application{}.run(instance);
    if (SUCCEEDED(hr))
        CoUninitialize();
    CloseHandle(mutex);
    return result;
}
