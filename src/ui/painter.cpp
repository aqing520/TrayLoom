#include "painter.h"
#include <shellapi.h>

namespace trayloom {
using namespace D2D1;

ID2D1Bitmap* Panel::Resources::processIcon(const Process& row) {
    if (row.members.empty())
        return nullptr;
    auto pid = row.members.front().id.pid;
    if (icons.size() >= 64)
        icons.clear();
    auto [it, created] = icons.try_emplace({pid, row.name});
    auto& image = it->second;
    if (!created)
        return image.Get();
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h)
        return nullptr;
    wchar_t path[MAX_PATH]{};
    DWORD size = MAX_PATH;
    bool ok = QueryFullProcessImageNameW(h, 0, path, &size) != FALSE;
    CloseHandle(h);
    if (!ok || size < 3 || path[1] != L':')
        return nullptr;
    wchar_t root[] = {path[0], L':', L'\\', 0};
    if (GetDriveTypeW(root) != DRIVE_FIXED)
        return nullptr;
    HICON icon{};
    if (ExtractIconExW(path, 0, &icon, nullptr, 1) != 1 || !icon)
        return nullptr;
    BITMAPINFO b{};
    b.bmiHeader = {sizeof(BITMAPINFOHEADER), 32, -32, 1, 32, BI_RGB};
    HDC dc = CreateCompatibleDC(nullptr);
    void* data = nullptr;
    auto bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, &data, nullptr, 0);
    if (bmp) {
        auto old = SelectObject(dc, bmp);
        memset(data, 0, 4096);
        DrawIconEx(dc, 0, 0, icon, 32, 32, 0, nullptr, DI_NORMAL);
        GdiFlush();
        target->CreateBitmap(SizeU(32, 32), data, 128,
                             BitmapProperties(PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                             &image);
        SelectObject(dc, old);
        DeleteObject(bmp);
    }
    DeleteDC(dc);
    DestroyIcon(icon);
    return image.Get();
}

bool Panel::Resources::init() {
    auto props = RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                        PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) &&
           SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
                                         reinterpret_cast<IUnknown**>(writer.GetAddressOf()))) &&
           SUCCEEDED(factory->CreateDCRenderTarget(&props, &target)) &&
           SUCCEEDED(target->CreateSolidColorBrush(ColorF(0u), &brush));
}

IDWriteTextFormat* Panel::Resources::font(int size, bool bold, bool icon) {
    auto& f = formats[size + (bold ? 100 : 0) + (icon ? 200 : 0)];
    if (!f) {
        if (FAILED(writer->CreateTextFormat(icon ? L"Segoe MDL2 Assets" : L"Segoe UI", nullptr,
                                            bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, float(size), L"zh-CN",
                                            &f)))
            return nullptr;
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER};
        ComPtr<IDWriteInlineObject> mark;
        if (SUCCEEDED(writer->CreateEllipsisTrimmingSign(f.Get(), &mark)))
            f->SetTrimming(&trim, mark.Get());
    }
    return f.Get();
}

ID2D1SolidColorBrush* Painter::ink(unsigned rgb, float alpha) {
    res.brush->SetColor(ColorF(rgb, alpha));
    return res.brush.Get();
}

void Painter::text(const wstring& msg, float x, float mid, float w, int size, unsigned color,
                   DWRITE_TEXT_ALIGNMENT align, bool bold, bool icon) {
    auto f = res.font(size, bold, icon);
    if (!f)
        return;
    f->SetTextAlignment(align);
    dc->DrawTextW(msg.c_str(), UINT32(msg.size()), f, RectF(x, mid - size, x + w, mid + size), ink(color),
                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Painter::line(float x, float y, float x2, float y2, unsigned color, float width) {
    dc->DrawLine(Point2F(x, y), Point2F(x2, y2), ink(color), width);
}

void Painter::box(float x, float y, float w, float h, float radius, unsigned color, float opacity) {
    dc->FillRoundedRectangle(RoundedRect(RectF(x, y, x + w, y + h), radius, radius), ink(color, opacity));
}
} // namespace trayloom
