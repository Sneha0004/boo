# Boo for Windows: handoff

Boo is a small pixel-art ghost that lives on the desktop. It floats above other windows, drifts
near the sides of the screen, can be petted, dragged and thrown, falls asleep when ignored, and
wakes up to go and nudge a real button or window. A finished Mac version exists (about 1,600 lines
of Swift, no dependencies).

**The job:** build the same app for Windows as a native app. Same behaviour, same look, same
settings. No Windows code has been written yet, and nothing in the Windows sections below has been
tested on a Windows machine. The Mac behaviour described here comes from the working source.

If this document and the Swift source disagree about behaviour, the source wins.

## What's in this folder

| Path | What it is |
| --- | --- |
| `HANDOFF.md` | This file |
| `Boo.ico` | App icon, 16 to 256 px, ready to use |
| `mac/Sources/` | The whole Mac app. Start with `Ghost.swift` |
| `mac/Resources/*.png` | The sprite strips. Use these as they are |
| `mac/art/*.gif` | The original GIFs the strips were made from |
| `mac/tools/` | Python scripts that turn the GIFs into strips. `make_sprites.py` works on Windows (needs Pillow). `make_icon.py` is Mac-only |
| `mac/README.md` | The Mac app's own readme |
| `reference/overview.png` | **Look at this first.** Every state, drawn by the Mac code |
| `reference/01` to `08` | Exact 112x100 renders to compare the Windows drawing against |
| `reference/look-*.png` | Emotes. Their positions are random, so compare by eye |
| `reference/trace-*.csv` | Frame-by-frame movement recorded from the Mac code |
| `reference/settings-window-mac.png` | The Mac settings window. The small grey notes are right-aligned only because of how it was captured; left-align them |

## 1. Rules for the character

These came from the owner and are easy to break by accident.

- Boo is **grumpy** most of the time. Bats and spider webs suit it. Bows, ribbons and musical notes don't.
- **Every animation needs a visible reason on screen. Never play one at random.**
- The hand-out animation is a **nudge**, not a wave. It means "I've been ignored, look at me", and the
  hand must land on something that is really there.
- The twirl, with X eyes, means dizzy or "something went wrong". Using it for double-click and for
  being thrown is fine.
- Petting by rubbing the pointer over it, with hearts, is liked. Keep it.
- It stays out of the way: near the sides, sometimes along the top or bottom, never idling mid-screen
  unless someone put it there.

Not decided yet, so ask before building: a separate wave animation (the owner plans to draw it), and
the final reaction to a single click (a flinch for now).

## 2. What it does

| Do this | Boo does this |
| --- | --- |
| Rub the pointer back and forth over it | Closes its eyes, shuffles, hearts. Works on a sleeping Boo too (hearts, but it stays asleep) |
| Click | Flinches: the hem wobbles |
| Click a sleeping Boo | Wakes with a "!", and bats fly out if it had cobwebs |
| Keep clicking (5 pokes, each within 0.9 s of the last) | Releases 6 bats and flees to the other side |
| Double-click | Twirls twice |
| Drag | Dangles from the pointer, hem trailing, no shadow |
| Drop gently in the open | That becomes its home. It stays around there |
| Drop gently at a side | Goes back to drifting as usual |
| Throw (faster than 700 pt/s) | Twirls 3 times and bounces off the screen edges |
| Ignore for 5 minutes | Goes to a side if it's in the way, sleeps, fades to 70% opacity |
| 40 s asleep / 120 s asleep | One cobweb / a second web and a spider that bobs on a thread |
| Ignore for 5 to 10 more minutes | Wakes by itself, then goes to nudge something |
| Right-click, or the tray icon | The menu |

It hides while something is full screen. A maximised window doesn't count.

**Menu:** Nudge Something, Twirl, Wake Up / Go to Sleep, Come Here | Follow My Cursor (tick),
Wander Around (tick), Size > Small / Medium / Large | Settings..., Quit Boo.

### Settings and defaults

| Key | Default | Range | Meaning |
| --- | --- | --- | --- |
| `scale` | 3 | 2, 3, 4 | Size: Small, Medium, Large |
| `weight` | 1.25 | 0.5 to 3 | Heavier means shorter throws, weaker bounces, smaller flinches |
| `hidesInFullScreen` | true | | |
| `follows` | false | | Sit just below and right of the pointer |
| `wanders` | true | | Disabled in the window while `follows` is on |
| `sideArea` | 0.15 | 0.05 to 0.5 | Share of the screen width it keeps to, on each side |
| `sleepAfterMinutes` | 5 | 1, 5, 10, 15, 30, 0 = never | |
| `napMinutes` | 5 | 2, 5, 10, 20, 0 = until woken | Nap is random between this and twice this |
| `sleepSeeThrough` | 0.3 | 0 to 0.8 | Opacity asleep is 1 minus this |
| `cobwebs` | true | | |
| `nudges` | true | | Nudge something after waking up |
| `position`, `home` | | | Saved on drop and on quit. `home` may be empty |

Plus "Open at login", which is read from the system and not stored. Changes apply immediately, with
no OK button. Only assign `scale`, `follows` and `wanders` when they really changed, because setting
the last two interrupts whatever Boo is doing.

## 3. How the Mac app is built

| File | Job | On Windows |
| --- | --- | --- |
| `Ghost.swift` | All behaviour and movement. No drawing | Port line by line |
| `GhostView.swift` | Draws the picture. Also mouse handling | Port the drawing; redo the mouse part |
| `Sprites.swift` | Loads strips, emote and cobweb pixels | Port |
| `Surroundings.swift` | Finds windows and buttons to nudge, detects full screen | Rewrite with Windows APIs, same rules |
| `Settings.swift` | Settings window and defaults | Rewrite, same content |
| `main.swift` | Windows, timer, menu, sleep/wake events | Rewrite |

**Two windows.** One shows the ghost and ignores the mouse completely. A second, invisible one covers
just the body (26x44 art pixels) and takes the mouse. This way clicks on the empty area around Boo
reach whatever is underneath, and the system reports the pointer arriving, so nothing polls for it.

**One timer that never repeats on its own.** After each tick, `Ghost.nextUpdate` says how many seconds
until anything could look different, and the app sleeps until then: 2 or 3 wakeups a second at rest,
30 to 60 only while moving. Everything stops while the display is off or the session is inactive.
Keep this. It's why Boo costs almost nothing to run.

**Tick order:** full-screen check (at most every 4 s; if hidden, look again in 5 s) > `ghost.tick(dt, mouse, buttonDown)`
with dt clamped to 0.001...2 > place windows > set opacity > redraw only if `pictureKey` changed >
schedule the next tick. Movement uses at most 0.05 s of dt, so a long rest never becomes a jump.

**States:** idle, nudge, twirl, bliss, dozing, asleep, waking. `advanceAct()` holds the transitions.
Its `switch` relies on case order (first match wins), so keep the order.

**Nudging:** look around in the background > pick the first target Boo has room to stand beside >
fly there so that the fingertip lands exactly on the contact point > check the target is still
there > play the nudge (5.2 s), checking every 0.3 s that the target hasn't moved. If it moved on
the way, look again, up to 3 times. If there's no target, use the nearest screen edge. The `search` counter discards answers
that arrive after plans changed.

### Sprites

Each strip has 56x64 frames. The top row is the ghost and the bottom row is its shadow.

| Strip | Frames | Played as |
| --- | --- | --- |
| `idle` | 16 | 0.2 s each. Frame 10 (eyes closed) is also the petting pose |
| `nudge` | 15 | 0.2 s each: 0, 1, then 2-12 twice, then 13, 14 |
| `twirl` | 10 | 0.07 s each, so 0.7 s per turn |
| `sleep` | 9 | Dozing: 0-8 at 0.2 s. Asleep: 7 and 6 alternating at 0.9 s. Waking: 8 to 0 at 0.07 s |

Many idle frames are identical. `Strip.looks` maps each to the first one that looks the same, which
lets Boo rest longer between redraws.

### Drawing

Everything is composed on a **112x100 art-pixel canvas** at 1:1, then scaled up with nearest-neighbour.
The body's centre is at (56, 33) **measured from the bottom-left**. The Mac canvas has y pointing up:

- A 1x1 pixel filled at y lands on row `99 - y` counted from the top.
- The sprite sits at the canvas bottom: x = 28, and y = 36 from the top.
- The shadow is drawn first, is skipped while held, and is never swayed or mirrored.
- Nudging left mirrors the body around the canvas centre. Lean and sway multiply by `facing` to compensate.
- Lean slides rows of pixels sideways: `round(lean * facing * d * d)` with `d = max(0, (row - 14) / 40)`.
- Then cobwebs, then emotes. Emotes get a 1 px dark outline and fade over their last 0.4 s.

## 4. Suggested Windows approach

**C# on the current .NET LTS**, with thin P/Invoke for the windows. WinForms gives the message loop,
tray icon and menu. WPF is used only for the settings window, created when opened and dropped when
closed. It's native, needs no browser runtime, and the Swift code translates almost directly.
Avoid Electron or similar: a permanent browser process defeats the point of an app this light.
C++ or Rust with plain Win32 would use less memory, at the cost of a slower port, if that ever matters.

    Boo.csproj          net10.0-windows (or the current LTS), UseWindowsForms + UseWPF, PerMonitorV2, Boo.ico
    Ghost.cs            port of Ghost.swift. No Windows calls in here
    Renderer.cs         112x100 canvas, then scaled up
    Sprites.cs          strips, emotes, cobwebs
    Surroundings.cs     windows, UI Automation, full screen
    GhostWindow.cs      the layered picture window
    TouchWindow.cs      the invisible mouse window
    App.cs              timer, tray, menu, system events
    Settings.cs         JSON file, plus the settings window

Pass the screen list and the random generator into `Ghost` from outside. The Swift version asks the
system for screens directly. Injecting them is what makes the traces in section 6 testable.

### Mac to Windows

| Mac | Windows |
| --- | --- |
| Borderless floating panel | `WS_POPUP` with `WS_EX_LAYERED`, `WS_EX_TOPMOST`, `WS_EX_TOOLWINDOW`, `WS_EX_NOACTIVATE` |
| Picture ignores the mouse | Add `WS_EX_TRANSPARENT` to the picture window |
| Layer contents scaled by the GPU | `UpdateLayeredWindow` with a premultiplied BGRA bitmap. Scale by whole numbers yourself |
| `panel.alphaValue` | `SourceConstantAlpha` in the same `UpdateLayeredWindow` call |
| Mouse entered / moved / exited | `WM_MOUSEMOVE`, `TrackMouseEvent`, `WM_MOUSELEAVE`; `SetCapture` while dragging |
| `NSEvent.mouseLocation`, pressed buttons | `GetCursorPos`, `GetAsyncKeyState` |
| `NSScreen` frame / visibleFrame | `EnumDisplayMonitors`, `GetMonitorInfo`: `rcMonitor` / `rcWork` |
| Window list | `EnumWindows` (already front to back) |
| Accessibility tree | UI Automation, ideally the COM `IUIAutomation` client |
| Display sleep and wake | `RegisterPowerSettingNotification` with `GUID_CONSOLE_DISPLAY_STATE` |
| User switched away | `WTSRegisterSessionNotification`: lock, unlock, connect, disconnect |
| App or space changed | `SetWinEventHook(EVENT_SYSTEM_FOREGROUND)`, out of context |
| Low power mode (limits to 30 fps) | `GetSystemPowerStatus`, battery saver flag |
| `UserDefaults` | `%LOCALAPPDATA%\Boo\settings.json` |
| Open at login | `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` |
| Menu bar icon | Tray icon. The Mac one is the 20x20 crop at (17, 9) of the first idle frame |
| No Dock icon | `WS_EX_TOOLWINDOW` keeps it out of the taskbar and Alt+Tab |

## 5. Where the port will go wrong if you're not careful

**Coordinates**
1. The Mac's y axis points **up** and Windows' points **down**. Leave `Ghost` in y-up and convert only at its
   edges: `y_up = primaryMonitorHeight - y_down`, for the mouse, screens, targets and window placement.
   Flipping signs inside `Ghost` invites mistakes and makes the traces useless.
2. Declare **Per-Monitor V2** DPI awareness, or every coordinate will be subtly wrong on scaled displays.
3. The Mac measures in points; Windows will give you physical pixels. Run `Ghost` in physical pixels
   and add `unit = monitorDpi / 96`:
   - Art pixel size becomes `max(1, round(scaleSetting * unit))`. It must be a whole number, or pixels come out
     uneven at 125% and 150%. This is what `scale` means inside `Ghost`.
   - Multiply every distance and speed that isn't already multiplied by `scale` by `unit`. These are the
     bare numbers in `letGo`, `nearestScreenEdge`, `stroll`, `slipOut`, `fleeAcrossScreen`, `spotBeside`,
     `steer`, `isAtSide`, `settle`, `feelStrokes` (6) and the drag threshold (4).
   - In `move`, the lean target divides velocity by 70. Use `70 * unit`. Lean itself, the flinch (90) and particle
     positions are in art pixels, so leave them alone.
   - Refresh on `WM_DISPLAYCHANGE`, `WM_DPICHANGED` and work area changes.

**Numbers**

4. Swift's `.rounded()` rounds halves away from zero. C#'s `Math.Round` rounds halves to even. Use
   `MidpointRounding.AwayFromZero` everywhere. `Int(x)` and `(int)x` both truncate, so those match.

**Mouse**

5. A layered window **lets clicks through wherever its alpha is 0**. The touch window must be filled with alpha 1
   out of 255: invisible, but clickable.
6. Don't use `WM_LBUTTONDBLCLK` for the double-click. Windows sends it on every *second* click, while the
   Mac counts 1, 2, 3, 4... and twirls only on exactly 2, so rapid poking would keep twirling and hardly ever
   reach the bats. Count clicks yourself with `GetDoubleClickTime` and `SM_CXDOUBLECLK` / `SM_CYDOUBLECLK`.
   Act on button up, as the Mac does.
7. Boo must never take focus. Return `MA_NOACTIVATE` from `WM_MOUSEACTIVATE`.
8. A menu opened from a window that never activates may not close when you click elsewhere. Give the
   menu a hidden owner window and call `SetForegroundWindow` on it first.
9. Don't move the touch window while Boo is held. While it's moving, 10 times a second is enough.

**Finding windows**

10. `GetWindowRect` includes invisible resize borders several pixels wide, so Boo would nudge thin air. Use
    `DwmGetWindowAttribute(DWMWA_EXTENDED_FRAME_BOUNDS)`.
11. Skip windows that are invisible, minimised, cloaked (`DWMWA_CLOAKED`: suspended store apps and other virtual desktops),
    60x40 or smaller, Boo's own, or the shell's (`Progman`, `WorkerW`, `Shell_TrayWnd`, `Shell_SecondaryTrayWnd`).
    Also skip click-through overlays (`WS_EX_TRANSPARENT`), such as those from graphics drivers. They can
    cover the whole screen and make every target look hidden.
12. The Mac treats small windows (under 640x420 points) as dialogs. On Windows also count class `#32770` and
    owned windows (`GetWindow(GW_OWNER)`).
13. **Full screen:** take the frontmost window covering over half the monitor. It's full screen if it covers all of `rcMonitor`,
    unless it's just maximised (`IsZoomed` and still has `WS_CAPTION`). That exception matters when the taskbar auto-hides.
    Test browsers, a video player and a borderless game.

**UI Automation**

14. Run it on a background thread with short timeouts, and keep the Mac limits: 1.2 s in total, 4,000 elements, 60 candidates,
    6 results. A hung app must not hang Boo. Use a cache request so each element isn't a separate round trip.
15. **Read only the control type and bounding rectangle, never names or values.** Boo promises that it doesn't read what things say.
16. Check that a target is really visible with `ElementFromPoint`, as `isOnTop` does. Scrolled-away items still report positions.
17. Windows needs no permission for this, so the "Allow..." row has no equivalent. Suggested: a "Buttons and text" switch,
    on by default, and a footer saying "It sees where buttons and text are, not what they say."
    Browsers may switch on their accessibility support when asked, which costs them some speed.
    Windows running as administrator can't be inspected. Boo should fall back to their edges, not ask for admin rights.

**Timing**

18. Ordinary Windows timers tick about every 15.6 ms, which makes 60 fps uneven. While moving, use a waitable timer with
    `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` (Windows 10 1803 or later). At rest, use an ordinary timer. Don't call
    `timeBeginPeriod` permanently, since it costs battery.
19. Windows sends `WM_MOUSEMOVE` even when the pointer is still but a window moved under it. Ignore it if the position is unchanged.
20. Boo must keep moving while its own menu is open.

**Housekeeping**

21. Allow only one copy to run (a named mutex). macOS did this for free.
22. If the saved position is on a monitor that's gone, bring Boo back on screen.
23. Tool windows should appear on every virtual desktop. Check this, since the Mac version does.
24. Task Manager can disable a startup entry without removing it. Read `StartupApproved\Run` too, so the switch tells the truth.

## 6. How to know it's right

**Drawing.** Render the same states and compare with `reference/01` to `08`, allowing a difference of 1 per colour channel. Half-transparent pixels (shadow,
web lines) may differ slightly more because of alpha rounding. The state for each:

| File | State |
| --- | --- |
| `01-idle` | idle, frame 0 |
| `02-nudge-right`, `03-nudge-left` | nudge, frame 4, facing 1 and -1, sway 1 and -1 |
| `04-twirl` | twirl, frame 3 |
| `05-held-dragged-right` | idle frame 0, held, lean -6.1065 |
| `06-asleep` | asleep, frame 7, no webs |
| `07-asleep-one-web` | asleep, frame 7, cobwebs 1 |
| `08-asleep-two-webs-spider` | asleep, frame 7, cobwebs 2, spiderDrop 10 |

**Movement.** The traces have nothing random in them. Use the work area from the first line, scale 3, weight 1.25, `unit` 1,
one screen, wandering off, sleep off, starting at the centre of the work area, 1/60 s per step. Each row is the state after that tick.
Match to about 0.01.

- `trace-come-here`: `come(to: centre + (-300, +150))` before step 0.
- `trace-throw`: placed 800 left of the work area's right edge, grabbed there, dragged by (30, 12) per step, let go just before
  step 15's tick, bounces off the right edge.
- `trace-follow`: `follows` on, pointer still for 60 steps, then moving by (4, -2) per step for 100. Boo starts under the
  pointer, so it briefly counts as petted (`bliss`). That's expected.

`reference/how-these-were-made/main.swift` is the script that produced them.

**By hand, on the real machine:**

- [ ] Clicks right beside Boo reach the window underneath
- [ ] Typing in another app isn't interrupted by clicking, petting or dragging Boo
- [ ] Pixels are even and sharp at 100%, 125%, 150% and 200%
- [ ] Moves correctly between two monitors with different scaling, including one left of or above the main one
- [ ] The fingertip touches the visible edge of a window, facing both ways
- [ ] Nudges a button in File Explorer, a browser and Settings
- [ ] Hides for full-screen video, stays for a maximised window, comes back afterwards
- [ ] Six quick clicks bring out the bats
- [ ] Lock and unlock, display off and on, and unplugging a monitor all leave it working
- [ ] Close to 0% CPU at rest

To test sleep without waiting, use "Go to Sleep" in the menu. Webs appear after 40 s and 120 s.

## 7. Suggested order

1. Port `Ghost`, `Sprites` and the renderer, and pass the checks in section 6. No window needed yet.
2. The picture window, the timer and DPI handling. Boo floats and drifts.
3. The touch window: petting, clicking, dragging, throwing.
4. Tray icon, menu, settings.
5. Full screen, display sleep, locking.
6. Nudging window edges, then buttons and text.
7. Package it. A self-contained single `.exe` is easiest to share but large; one that needs the .NET runtime is small.
   An unsigned `.exe` downloaded from the internet triggers a SmartScreen warning.
   That's fine for personal use, but public sharing needs code signing.
