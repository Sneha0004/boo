// A small window with one text field and one button: writing a message, or pairing.
#pragma once
#include "win.h"
#include <functional>
#include <string>

namespace Prompt {
struct Request {
    std::wstring title, note, button, start;
    int limit = 500;
    bool multiline = false;
    bool mayBeEmpty = false;
    std::function<std::wstring()> status = [] { return std::wstring(); };
    /// Says what's wrong, or nothing when it's done and the window can close.
    std::function<std::wstring(const std::wstring &)> done;
};
void show(Request);                                    // replaces the one that is open
void refresh();                                        // the status or the colours changed
}
