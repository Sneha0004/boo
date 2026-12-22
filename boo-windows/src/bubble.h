// The speech bubble: a pixel frame at Boo's own pixel size around ordinary, readable text.
#pragma once
#include "picture.h"
#include <functional>
#include <memory>
#include <string>

class Bubble {
public:
    std::function<void()> clicked = [] {};
    bool isOpen() const { return open; }
    HWND window() const { return handle; }
    void show(const std::wstring &text, const std::wstring &footer);
    void setFooter(const std::wstring &footer);
    void close();
    void setHidden(bool);                              // during full screen
    /// Beside the body, on the roomier side. All in screen pixels, y down.
    void place(const RECT &body, const RECT &area, int pixel, double unit);
private:
    struct Tools;
    std::shared_ptr<Tools> tools;                      // only while open: the text engine is the heavy part
    HWND handle = nullptr;
    Picture picture;
    bool open = false, hidden = false, stale = true;
    std::wstring text, footer;
    int side = 1, tailRow = 0, pixel = 0;
    double unit = 0;
    int maxHeight = 0;
    int columns = 0, rows = 0;
    ULONGLONG shownAt = 0;
    void measure(int maxTextHeight);
    bool draw();
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
};
