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
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\TrayLoom.Strip.1");
    if (!mutex)
        return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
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
