#pragma once
#include "panel.h"
#include "theme.h"
#include <trayloom/format.h>
#include <ole2.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <map>

namespace trayloom {
using Microsoft::WRL::ComPtr;
struct Panel::Resources {
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> writer;
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    std::map<int, ComPtr<IDWriteTextFormat>> formats;
    std::map<std::pair<DWORD, wstring>, ComPtr<ID2D1Bitmap>> icons;
    ID2D1Bitmap* processIcon(const Process& row);
    bool init();
    IDWriteTextFormat* font(int size, bool bold, bool icon);
};

inline constexpr auto left = DWRITE_TEXT_ALIGNMENT_LEADING, center = DWRITE_TEXT_ALIGNMENT_CENTER,
                      right = DWRITE_TEXT_ALIGNMENT_TRAILING;
struct Painter {
    Panel::Resources& res;
    Theme c;
    ID2D1DCRenderTarget* dc;
    ID2D1SolidColorBrush* ink(unsigned rgb, float alpha = 1);
    void text(const wstring& msg, float x, float mid, float w, int size, unsigned color,
              DWRITE_TEXT_ALIGNMENT align = left, bool bold = false, bool icon = false);
    void line(float x, float y, float x2, float y2, unsigned color, float width = 1);
    void box(float x, float y, float w, float h, float radius, unsigned color, float opacity = 1);
};
} // namespace trayloom
