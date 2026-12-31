#include "monitors/fps.h"
#include <chrono>
#include <cstdio>
#include <d3d11.h>
#include <thread>
#include <wrl/client.h>

using namespace trayloom;
using Microsoft::WRL::ComPtr;

// Opt-in integration test. Only observe this test's own hidden swap chain.
int main() {
    HWND window = CreateWindowW(L"STATIC", L"Frame test", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = window;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11Device> device;
    if (!window || FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                                        D3D11_SDK_VERSION, &desc, &swap, &device, nullptr, nullptr))) {
        puts("A D3D11 device is required");
        return 1;
    }
    FpsMonitor monitor;
    auto sample = [&] { return monitor.sample(GetCurrentProcessId(), GetTickCount64()); };
    using namespace std::chrono;
    for (int hz : {60, 120}) {
        if (sample().denied) {
            puts("Check Performance Log Users membership");
            return 1;
        }
        const auto start = steady_clock::now();
        for (int i = 0; i < hz * 4; ++i) {
            std::this_thread::sleep_until(start + microseconds(1000000LL * i / hz));
            swap->Present(0, DXGI_PRESENT_TEST);
            if (swap->Present(0, 0) != S_OK)
                return 1;
            if (i && i % hz == 0)
                sample();
        }
        const auto fps = sample();
        printf("%d Hz: %.2f FPS, average %.2f, low %.2f, %.2f ms\n", hz, fps.current, fps.average, fps.low, fps.ms);
        if (fps.pid != GetCurrentProcessId() || std::abs(fps.current - hz) > hz * .12 ||
            std::abs(fps.average - hz) > hz * .1 || !(fps.low > 0 && fps.low <= fps.average + .01) ||
            std::abs(fps.ms * fps.current - 1000.) > .01 || fps.points.empty() || fps.points.back().r.value < 0)
            return 1;
        Sleep(2400);
        if (sample().current >= 0 || monitor.sample(0, GetTickCount64()).current >= 0)
            return 1;
        monitor.reset();
    }
    swap.Reset();
    DestroyWindow(window);
    puts("PASS: live FPS, test presents, timeout, shutdown and restart");
}
