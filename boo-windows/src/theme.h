// Colours and smooth shapes shared by the windows that people type or click in.
#pragma once
#include "win.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

inline double limited(double v, double lo, double hi) { return v >= lo ? std::min(v, hi) : lo; }

struct Theme { COLORREF back, card, border, text, dim, track, accent, knob, segment; };
inline const Theme lightTheme{RGB(243, 243, 243), RGB(252, 252, 252), RGB(226, 226, 226), RGB(28, 28, 30), RGB(100, 100, 106),
                       RGB(203, 203, 208), RGB(98, 86, 160), RGB(255, 255, 255), RGB(236, 236, 238)};
inline const Theme darkTheme{RGB(32, 32, 34), RGB(43, 43, 46), RGB(60, 60, 64), RGB(240, 240, 242), RGB(164, 164, 172),
                      RGB(88, 88, 94), RGB(142, 130, 207), RGB(255, 255, 255), RGB(56, 56, 60)};

inline bool prefersDark() {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
                 RRF_RT_REG_DWORD, nullptr, &light, &size);
    return !light;
}

// Smooth shapes, worked out per pixel: GDI has none.
struct Painter {
    uint32_t *bits;
    int w, h;
    void round(double x, double y, double width, double height, double radius, COLORREF c, double alpha = 1) {
        radius = std::min({radius, width / 2, height / 2});
        double cx = x + width / 2, cy = y + height / 2, hx = width / 2 - radius, hy = height / 2 - radius;
        for (int j = std::max(0, int(y) - 1); j < std::min(h, int(y + height) + 2); j++)
            for (int i = std::max(0, int(x) - 1); i < std::min(w, int(x + width) + 2); i++) {
                double dx = std::fabs(i + 0.5 - cx) - hx, dy = std::fabs(j + 0.5 - cy) - hy;
                double d = std::hypot(std::max(dx, 0.0), std::max(dy, 0.0)) + std::min(std::max(dx, dy), 0.0) - radius;
                double a = limited(0.5 - d, 0, 1) * alpha;
                if (a <= 0) continue;
                uint32_t &q = bits[j * w + i];
                auto mix = [&](int shift, int v) { return uint32_t(((q >> shift) & 255) * (1 - a) + v * a + 0.5) << shift; };
                q = mix(16, GetRValue(c)) | mix(8, GetGValue(c)) | mix(0, GetBValue(c));
            }
    }
};

inline COLORREF blend(COLORREF a, COLORREF b, double t) {
    auto m = [t](int x, int y) { return int(x + (y - x) * t + 0.5); };
    return RGB(m(GetRValue(a), GetRValue(b)), m(GetGValue(a), GetGValue(b)), m(GetBValue(a), GetBValue(b)));
}
