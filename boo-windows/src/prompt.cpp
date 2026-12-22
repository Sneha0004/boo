#include "prompt.h"
#include "profile.h"
#include "theme.h"
#include <dwmapi.h>
#include <richedit.h>

namespace {
struct Window {
    Prompt::Request ask;
    HWND window = nullptr, field = nullptr;
    HFONT text = nullptr, bold = nullptr, fine = nullptr;
    WNDPROC original = nullptr;
    double unit = 1;
    bool dark = false, pressing = false;
    std::wstring problem;
    RECT card{}, button{}, note{}, status{};
    int px(double v) const { return int(std::round(v * unit)); }
};
Window *open_ = nullptr;

std::wstring content(Window &p) {
    // What the person sees as one new line is "\r" here.
    GETTEXTLENGTHEX size{GTL_NUMCHARS | GTL_PRECISE, 1200};
    int n = int(SendMessageW(p.field, EM_GETTEXTLENGTHEX, WPARAM(&size), 0));
    std::wstring s(size_t(std::max(n, 0)) + 1, 0);
    GETTEXTEX how{DWORD(s.size() * sizeof(wchar_t)), GT_DEFAULT, 1200, nullptr, nullptr};
    s.resize(size_t(SendMessageW(p.field, EM_GETTEXTEX, WPARAM(&how), LPARAM(s.data()))));
    for (auto &c : s) if (c == L'\r' || c == L'\v') c = L'\n';
    size_t a = s.find_first_not_of(L" \t\n"), b = s.find_last_not_of(L" \t\n");
    return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
}

void submit(Window &p) {
    std::wstring s = content(p);
    if (s.empty() && !p.ask.mayBeEmpty) return;
    p.problem = p.ask.done(s);
    if (p.problem.empty()) DestroyWindow(p.window);
    else InvalidateRect(p.window, nullptr, FALSE);
}

void dress(Window &p) {
    p.dark = prefersDark();
    BOOL dark = p.dark;
    DwmSetWindowAttribute(p.window, 20, &dark, sizeof dark);
    const Theme &t = p.dark ? darkTheme : lightTheme;
    SendMessageW(p.field, EM_SETBKGNDCOLOR, 0, LPARAM(t.card));
    CHARFORMAT2W f{};
    f.cbSize = sizeof f;
    f.dwMask = CFM_COLOR | CFM_FACE | CFM_SIZE;
    f.crTextColor = t.text;
    f.yHeight = 15 * 15;                               // 15 pixels, in twentieths of a point
    wcscpy(f.szFaceName, L"Segoe UI");
    SendMessageW(p.field, EM_SETCHARFORMAT, SCF_ALL, LPARAM(&f));
    SendMessageW(p.field, EM_SETCHARFORMAT, SCF_DEFAULT, LPARAM(&f));
    InvalidateRect(p.window, nullptr, FALSE);
}

SIZE layout(Window &p) {
    const int m = p.px(16), w = p.px(380);
    int y = m;
    HDC dc = GetDC(p.window);
    HGDIOBJ old = SelectObject(dc, p.fine);
    if (!p.ask.note.empty()) {
        p.note = {m, y, w - m, y};
        DrawTextW(dc, p.ask.note.c_str(), -1, &p.note, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        p.note.right = w - m;
        y = p.note.bottom + p.px(12);
    }
    SelectObject(dc, old);
    ReleaseDC(p.window, dc);
    p.card = {m, y, w - m, y + p.px(p.ask.multiline ? 104 : 40)};
    y = p.card.bottom + p.px(12);
    p.button = {w - m - p.px(88), y, w - m, y + p.px(32)};
    p.status = {m, y, p.button.left - p.px(10), y + p.px(32)};
    MoveWindow(p.field, p.card.left + p.px(10), p.card.top + p.px(9), p.card.right - p.card.left - p.px(16), p.card.bottom - p.card.top - p.px(16), TRUE);
    return {w, y + p.px(32) + m};
}

void fonts(Window &p) {
    for (HFONT f : {p.text, p.bold, p.fine}) if (f) DeleteObject(f);
    auto font = [&](double size, int weight) {
        return CreateFontW(-p.px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    };
    p.text = font(14, FW_NORMAL);
    p.bold = font(14, FW_SEMIBOLD);
    p.fine = font(12, FW_NORMAL);
}

void fit(Window &p, UINT dpi, const RECT *where) {
    p.unit = dpi / 96.0;
    fonts(p);
    SIZE inner = layout(p);
    RECT r{0, 0, inner.cx, inner.cy};
    AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongPtrW(p.window, GWL_STYLE)), FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    POINT at;
    if (where) at = {where->left, where->top};
    else {
        POINT mouse{};
        GetCursorPos(&mouse);
        MONITORINFO info{sizeof info};
        GetMonitorInfoW(MonitorFromPoint(mouse, MONITOR_DEFAULTTONEAREST), &info);
        const RECT &a = info.rcWork;
        at = {std::clamp<LONG>(mouse.x - w / 2, a.left, std::max<LONG>(a.left, a.right - w)), std::clamp<LONG>(mouse.y - h / 2, a.top, std::max<LONG>(a.top, a.bottom - h))};
    }
    SetWindowPos(p.window, nullptr, at.x, at.y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

void paint(Window &p, HDC target) {
    RECT all;
    GetClientRect(p.window, &all);
    const Theme &t = p.dark ? darkTheme : lightTheme;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), all.right, -all.bottom, 1, 32, BI_RGB};
    void *bits = nullptr;
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) { DeleteDC(dc); return; }
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap), oldFont = SelectObject(dc, p.text);
    HBRUSH back = CreateSolidBrush(t.back);
    FillRect(dc, &all, back);
    DeleteObject(back);
    GdiFlush();
    Painter a{static_cast<uint32_t *>(bits), all.right, all.bottom};
    auto shape = [&](const RECT &r, double inset, double radius, COLORREF c) {
        a.round(r.left + inset, r.top + inset, r.right - r.left - 2 * inset, r.bottom - r.top - 2 * inset, radius, c);
    };
    shape(p.card, 0, p.px(8), t.border);
    shape(p.card, 1, p.px(8) - 1, t.card);
    bool ready = p.ask.mayBeEmpty || !content(p).empty();
    shape(p.button, 0, p.px(6), blend(t.back, t.accent, !ready ? 0.4 : p.pressing ? 0.8 : 1));

    SetBkMode(dc, TRANSPARENT);
    auto write = [&](const std::wstring &s, RECT where, HFONT font, COLORREF c, UINT how) {
        SelectObject(dc, font);
        SetTextColor(dc, c);
        DrawTextW(dc, s.c_str(), -1, &where, how | DT_NOPREFIX);
    };
    write(p.ask.note, p.note, p.fine, t.dim, DT_WORDBREAK);
    write(p.ask.button, p.button, p.bold, p.dark ? RGB(24, 20, 40) : RGB(255, 255, 255), DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    // Two lines at most, in the middle of the space left of the button.
    std::wstring s = p.problem.empty() ? p.ask.status() : p.problem;
    RECT r = p.status, size = r;
    SelectObject(dc, p.fine);
    DrawTextW(dc, s.c_str(), -1, &size, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
    r.top += std::max<LONG>(0, (r.bottom - r.top - (size.bottom - size.top)) / 2);
    write(s, r, p.fine, p.problem.empty() ? t.dim : p.dark ? RGB(255, 140, 150) : RGB(180, 40, 60), DT_WORDBREAK);
    BitBlt(target, 0, 0, all.right, all.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

LRESULT CALLBACK fieldProcedure(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    Window *p = open_;
    if (!p || p->field != w) return DefWindowProcW(w, m, wp, lp);
    bool newLine = p->ask.multiline && GetKeyState(VK_SHIFT) < 0;
    if (m == WM_KEYDOWN && wp == VK_ESCAPE) { DestroyWindow(p->window); return 0; }
    if (m == WM_KEYDOWN && wp == VK_RETURN && !newLine) { submit(*p); return 0; }
    if (m == WM_CHAR && (wp == L'\r' || wp == L'\n') && !newLine) return 0;
    return CallWindowProcW(p->original, w, m, wp, lp);
}

LRESULT CALLBACK procedure(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (!open_ || open_->window != w) return DefWindowProcW(w, m, wp, lp);
    Window &p = *open_;
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        paint(p, dc);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE) { p.problem.clear(); InvalidateRect(w, nullptr, FALSE); }
        return 0;
    case WM_ACTIVATE: if (LOWORD(wp)) SetFocus(p.field); return 0;
    case WM_SETFOCUS: SetFocus(p.field); return 0;
    case WM_LBUTTONDOWN:
        if (PtInRect(&p.button, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) { p.pressing = true; SetCapture(w); InvalidateRect(w, nullptr, FALSE); }
        return 0;
    case WM_LBUTTONUP: {
        bool hit = p.pressing && PtInRect(&p.button, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        if (p.pressing) ReleaseCapture();
        if (hit) submit(p);
        return 0;
    }
    case WM_CAPTURECHANGED: p.pressing = false; InvalidateRect(w, nullptr, FALSE); return 0;
    case WM_DPICHANGED: fit(p, LOWORD(wp), reinterpret_cast<RECT *>(lp)); dress(p); return 0;
    case WM_DESTROY:
        for (HFONT f : {p.text, p.bold, p.fine}) if (f) DeleteObject(f);
        SetWindowLongPtrW(p.field, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(p.original));
        delete open_;
        open_ = nullptr;
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}
} // namespace

void Prompt::show(Request r) {
    if (open_) DestroyWindow(open_->window);
    static HMODULE rich = LoadLibraryExW(L"msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!rich) return;
    HINSTANCE app = GetModuleHandleW(nullptr);
    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = procedure;
    c.hInstance = app;
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    c.hIcon = LoadIconW(app, MAKEINTRESOURCEW(1));
    c.lpszClassName = L"BooPrompt";
    RegisterClassExW(&c);
    auto *p = open_ = new Window;
    p->ask = std::move(r);
    std::wstring title = p->ask.title + (Profile::name.empty() ? L"" : L" (" + Profile::name + L")");
    p->window = CreateWindowExW(0, c.lpszClassName, title.c_str(), WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, 0, 100, 100, nullptr, nullptr, app, nullptr);
    DWORD style = WS_CHILD | WS_VISIBLE | (p->ask.multiline ? ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL : ES_AUTOHSCROLL);
    if (p->window) p->field = CreateWindowExW(0, L"RICHEDIT50W", L"", style, 0, 0, 10, 10, p->window, nullptr, app, nullptr);
    if (!p->field) {
        open_ = nullptr;
        if (p->window) DestroyWindow(p->window);
        delete p;
        return;
    }
    SendMessageW(p->field, EM_SETTEXTMODE, TM_PLAINTEXT | TM_MULTILEVELUNDO, 0);
    SendMessageW(p->field, EM_EXLIMITTEXT, 0, p->ask.limit);
    SetWindowTextW(p->field, p->ask.start.c_str());
    p->original = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(p->field, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(fieldProcedure)));
    SendMessageW(p->field, EM_SETEVENTMASK, 0, ENM_CHANGE);
    fit(*p, GetDpiForWindow(p->window), nullptr);
    dress(*p);
    ShowWindow(p->window, SW_SHOW);
    SetForegroundWindow(p->window);
    SetFocus(p->field);
}

void Prompt::refresh() {
    if (!open_) return;
    if (open_->dark != prefersDark()) dress(*open_);
    else InvalidateRect(open_->window, nullptr, FALSE);
}
