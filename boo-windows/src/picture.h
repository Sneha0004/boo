#pragma once
#include "win.h"
#include <cstdint>

/// A layered window's pixels.
struct Picture {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;
    uint32_t *bits = nullptr;
    int w = 0, h = 0;
    bool resize(int width, int height) {
        if (bits && w == width && h == height) return true;
        clear();
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
        dc = CreateCompatibleDC(nullptr);
        void *memory = nullptr;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &memory, nullptr, 0);
        if (!bitmap) { clear(); return false; }
        old = SelectObject(dc, bitmap);
        bits = static_cast<uint32_t *>(memory);
        w = width;
        h = height;
        return true;
    }
    void clear() {
        if (bitmap) { SelectObject(dc, old); DeleteObject(bitmap); }
        if (dc) DeleteDC(dc);
        *this = {};
    }
    bool showIn(HWND window, POINT at, BYTE alpha) {
        SIZE size{w, h};
        POINT origin{};
        BLENDFUNCTION how{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
        return UpdateLayeredWindow(window, nullptr, &at, &size, dc, &origin, 0, &how, ULW_ALPHA);
    }
};
