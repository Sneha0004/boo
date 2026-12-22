// Port of Surroundings.swift: finds dialogs, buttons, text and windows to nudge.
// Only ever asks where things are and what kind of thing they are, never what they say.
#pragma once
#include "win.h"
#include "ghost.h"

/// A place to nudge, in Windows' coordinates (y grows downwards).
struct Spot {
    POINT point;
    int direction;
    HWND window;
    RECT windowFrame;
    bool stillThere() const;
};

namespace Surroundings {
/// Looks in the background. Best targets first. Posts `message` to `receiver`
/// with wParam = ticket and lParam = a new std::vector<Spot>* that the receiver deletes.
void look(HWND receiver, UINT message, int ticket, bool insideWindows, double unit, unsigned seed);
bool isFullScreen(HMONITOR monitor);
}
