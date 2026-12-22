#include "bubble.h"
#include <algorithm>
#include <cmath>
#include <d2d1.h>
#include <dwrite.h>

namespace {
template <class T> void drop(T *&p) { if (p) p->Release(); p = nullptr; }
constexpr int tail = 6, border = 1, corner = 4;        // in art pixels
constexpr uint32_t paper = 0xFFF6F4FA, ink = 0xFF29213D;
}

struct Bubble::Tools {
    ID2D1Factory *d2d = nullptr;
    IDWriteFactory *write = nullptr;
    ID2D1DCRenderTarget *target = nullptr;
    IDWriteTextLayout *words = nullptr, *small = nullptr;
    float wordsHeight = 0, smallHeight = 0;

    Tools() {
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr, reinterpret_cast<void **>(&d2d));
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(&write));
        if (!d2d) return;
        D2D1_RENDER_TARGET_PROPERTIES p{};
        p.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;     // a still picture isn't worth waking the graphics card for
        p.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
        p.dpiX = p.dpiY = 96;
        d2d->CreateDCRenderTarget(&p, &target);
    }
    ~Tools() { drop(words); drop(small); drop(target); drop(write); drop(d2d); }

    IDWriteTextLayout *layout(const std::wstring &s, double size, double width, double height) {
        IDWriteTextFormat *format = nullptr;
        IDWriteTextLayout *result = nullptr;
        if (!write || FAILED(write->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                     DWRITE_FONT_STRETCH_NORMAL, float(size), L"", &format))) return nullptr;
        write->CreateTextLayout(s.c_str(), UINT32(s.size()), format, float(width), float(height), &result);
        drop(format);
        return result;
    }
};

void Bubble::show(const std::wstring &t, const std::wstring &f) {
    if (!handle) {
        WNDCLASSEXW c{sizeof c};
        c.lpfnWndProc = procedure;
        c.hInstance = GetModuleHandleW(nullptr);
        c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_HAND));
        c.lpszClassName = L"BooBubble";
        RegisterClassExW(&c);
        handle = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, c.lpszClassName, L"Boo", WS_POPUP,
                                 0, 0, 1, 1, nullptr, nullptr, c.hInstance, nullptr);
        if (!handle) return;
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
    text = t;
    footer = f;
    open = stale = true;
    shownAt = GetTickCount64();
    if (!tools) tools = std::make_shared<Tools>();
}

void Bubble::setFooter(const std::wstring &f) {
    if (f == footer) return;
    footer = f;
    stale = true;
}

void Bubble::close() {
    open = false;
    if (handle) ShowWindow(handle, SW_HIDE);
    picture.clear();
    tools.reset();
}

void Bubble::setHidden(bool h) {
    hidden = h;
    if (open && handle) { ShowWindow(handle, h ? SW_HIDE : SW_SHOWNOACTIVATE); }
}

/// Narrow for a few words, wider when it would get tall.
void Bubble::measure(int maxTextHeight) {
    drop(tools->words);
    drop(tools->small);
    double wide = 0;
    for (double width : {240.0, 340.0, 460.0}) {
        drop(tools->words);
        tools->words = tools->layout(text, 15 * unit, width * unit, maxTextHeight);
        DWRITE_TEXT_METRICS m{};
        if (tools->words) tools->words->GetMetrics(&m);
        tools->wordsHeight = std::min(m.height, float(maxTextHeight));
        wide = m.width;
        if (m.height <= std::min(200 * unit, double(maxTextHeight))) break;
    }
    tools->small = tools->layout(footer, 11 * unit, 460 * unit, 100);
    DWRITE_TEXT_METRICS m{};
    if (tools->small) tools->small->GetMetrics(&m);
    tools->smallHeight = m.height;
    wide = std::max<double>(wide, m.width);
    int pad = int(std::ceil(10 * unit / pixel));
    columns = int(std::ceil((wide + 1) / pixel)) + 2 * (pad + border);
    rows = int(std::ceil((tools->wordsHeight + 5 * unit + tools->smallHeight) / pixel)) + 2 * (pad + border) - 1;
}

bool Bubble::draw() {
    const int across = columns + tail, w = across * pixel, h = rows * pixel, left = side > 0 ? tail : 0;
    if (!picture.resize(w, h)) return false;
    // Work out the shape in art pixels, then what touches the outside is the outline.
    auto inside = [&](int x, int y) {
        int out = side > 0 ? tail - 1 - x : x - columns;   // how far into the tail
        if (out >= 0) return out < tail && y <= tailRow && y >= tailRow - (tail - 1 - out);
        x -= left;
        if (x < 0 || x >= columns || y < 0 || y >= rows) return false;
        double dx = std::max({corner - 0.5 - x, x - (columns - corner - 0.5), 0.0}), dy = std::max({corner - 0.5 - y, y - (rows - corner - 0.5), 0.0});
        return std::hypot(dx, dy) <= corner - 0.4;
    };
    for (int y = 0; y < rows; y++) {
        uint32_t *row = picture.bits + y * pixel * w, *out = row;
        for (int x = 0; x < across; x++) {
            uint32_t c = 0;
            if (inside(x, y)) c = inside(x - 1, y) && inside(x + 1, y) && inside(x, y - 1) && inside(x, y + 1) ? paper : ink;
            out = std::fill_n(out, pixel, c);
        }
        for (int i = 1; i < pixel; i++) std::copy_n(row, w, row + i * w);
    }
    ID2D1SolidColorBrush *dark = nullptr, *dim = nullptr;
    auto *t = tools->target;
    RECT all{0, 0, w, h};
    if (!t || FAILED(t->BindDC(picture.dc, &all))) return true;
    t->BeginDraw();
    t->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    D2D1_COLOR_F a{0.13f, 0.11f, 0.2f, 1}, b{0.45f, 0.42f, 0.55f, 1};
    t->CreateSolidColorBrush(&a, nullptr, &dark);
    t->CreateSolidColorBrush(&b, nullptr, &dim);
    int pad = (int(std::ceil(10 * unit / pixel)) + border) * pixel;
    D2D1_POINT_2F at{float(left * pixel + pad), float(pad - pixel / 2)};
    // Clipped, for the message that is taller than the screen. 4: emoji in colour.
    auto how = D2D1_DRAW_TEXT_OPTIONS(D2D1_DRAW_TEXT_OPTIONS_CLIP | 4);
    if (tools->words && dark) t->DrawTextLayout(at, tools->words, dark, how);
    at.y += tools->wordsHeight + float(5 * unit);
    if (tools->small && dim) t->DrawTextLayout(at, tools->small, dim, how);
    HRESULT done = t->EndDraw();
    drop(dark);
    drop(dim);
    if (done == HRESULT(0x8899000C)) stale = true;         // D2DERR_RECREATE_TARGET
    return true;
}

void Bubble::place(const RECT &body, const RECT &area, int newPixel, double newUnit) {
    if (!open || !handle || !tools) return;
    int height = area.bottom - area.top;
    if (stale || newPixel != pixel || newUnit != unit || height != maxHeight) {
        pixel = newPixel;
        unit = newUnit;
        maxHeight = height;
        measure(int(height - 80 * unit));
        stale = true;
    }
    int w = (columns + tail) * pixel, h = rows * pixel, gap = 2 * pixel;
    int roomRight = area.right - body.right, roomLeft = body.left - area.left;
    // Keep the side while it fits, so it doesn't flip back and forth in the middle.
    int now = side;
    if (stale || (now > 0 ? roomRight : roomLeft) < w + gap) now = roomRight >= roomLeft ? 1 : -1;
    int x = now > 0 ? body.right + gap : body.left - gap - w;
    x = std::max<int>(area.left, std::min<int>(x, area.right - w));
    int mouth = body.top + 14 * pixel;
    int y = std::max<int>(area.top, std::min<int>(mouth - h * 2 / 3, area.bottom - h));
    int row = std::clamp((mouth - y) / pixel, corner + 4, std::max(corner + 4, rows - corner - 2));
    bool redraw = stale || now != side || row != tailRow;
    side = now;
    tailRow = row;
    if (redraw) {
        stale = false;
        if (!draw()) return;
        picture.showIn(handle, {x, y}, 255);
    } else {
        SetWindowPos(handle, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    if (!hidden && !IsWindowVisible(handle)) ShowWindow(handle, SW_SHOWNOACTIVATE);
}

LRESULT CALLBACK Bubble::procedure(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    auto *self = reinterpret_cast<Bubble *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    // It may have popped up right under a click that was meant for something else.
    if (m == WM_LBUTTONUP && self && self->open && GetTickCount64() - self->shownAt > 700) { self->clicked(); return 0; }
    return DefWindowProcW(w, m, wp, lp);
}
