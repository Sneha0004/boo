// Everything that is remembered, and the settings window.
#pragma once
#include "win.h"
#include "ghost.h"

struct Settings {
    int scale = 3;
    double weight = 1.25;
    bool hidesInFullScreen = true;
    bool follows = false;
    bool wanders = true;
    double sideArea = 0.15;
    int sleepAfterMinutes = 5;         // 0 = never
    int napMinutes = 5;                // naps last between this and twice this; 0 = until woken
    double sleepSeeThrough = 0.3;
    bool cobwebs = true;
    bool nudges = true;
    bool seesInside = true;            // may nudge buttons and text, not just windows
    std::optional<Point> position, home;

    void load();
    void save() const;
};

namespace OpenAtLogin {
bool isOn();                           // also asks whether Task Manager has switched it off
bool set(bool on);
void repair();                         // the .exe may have been moved since
}

namespace SettingsWindow {
/// Opens it, or brings it to the front. `changed` is called after every change.
void show(Settings &settings, std::function<void()> changed);
/// The menu changed something, or the colours did.
void refresh();
}
