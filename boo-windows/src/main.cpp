// Port of main.swift and TouchView: the two windows, the timer, the mouse, the tray icon and the menu.
//
// One window shows the ghost and ignores the mouse completely. A second, invisible one covers just
// the body and takes the mouse, so clicks beside Boo reach whatever is underneath.
#include "win.h"
#include "bubble.h"
#include "picture.h"
#include "post.h"
#include "profile.h"
#include "prompt.h"
#include "renderer.h"
#include "settings.h"
#include "surroundings.h"
#include <cwchar>
#include <memory>
#include <deque>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <wtsapi32.h>
#include <algorithm>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
#endif

namespace {

enum : UINT { wmTick = WM_APP + 1, wmTray, wmFound, wmShowSettings, wmPost };
enum Command { cmdNudge = 1, cmdTwirl, cmdSleep, cmdCome, cmdFollow, cmdWander, cmdSmall, cmdMedium, cmdLarge, cmdSettings, cmdQuit, cmdSend, cmdAgain, cmdPair };

const wchar_t mainClass[] = L"BooMain";
// GUID_CONSOLE_DISPLAY_STATE
const GUID displayState{0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};
// GUID_ACDC_POWER_SOURCE and GUID_POWER_SAVING_STATUS
const GUID powerSource{0x5d3e9a59, 0xe9d5, 0x4b00, {0xa6, 0xbd, 0xff, 0x34, 0xff, 0x51, 0x65, 0x48}};
const GUID batterySaver{0xe00958c0, 0xc213, 0x4ace, {0xac, 0x77, 0xfe, 0xcc, 0xed, 0x2e, 0xee, 0xa5}};

double now() {
    static LARGE_INTEGER frequency = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) / double(frequency.QuadPart);
}

/// Never repeats on its own: each tick decides when the next one is needed. Both kinds keep going
/// while a menu is open. Resting uses an ordinary window timer, which wakes one thread, once, and
/// lets Windows batch it with others. Only smooth movement needs the precise one, on its own thread.
class Alarm {
public:
    void start(HWND receiver) {
        this->receiver = receiver;
        smooth = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!smooth) smooth = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
        CloseHandle(CreateThread(nullptr, 64 * 1024, [](void *self) -> DWORD {
            auto &a = *static_cast<Alarm *>(self);
            while (WaitForSingleObject(a.smooth, INFINITE) != WAIT_FAILED) PostMessageW(a.receiver, wmTick, 0, 0);
            return 0;
        }, this, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr));
    }
    void stop() {
        if (isSmooth) CancelWaitableTimer(smooth);
        if (isLazy) KillTimer(receiver, 1);
        isSmooth = isLazy = false;
    }
    void set(double seconds, double slack) {
        bool precise = seconds < 0.045;
        if (precise ? isLazy : isSmooth) stop();
        (precise ? isSmooth : isLazy) = true;
        if (precise) {
            LARGE_INTEGER due;
            due.QuadPart = -std::max<LONGLONG>(1, LONGLONG(seconds * 1e7));
            SetWaitableTimer(smooth, &due, 0, nullptr, nullptr, FALSE);
        } else {
            SetCoalescableTimer(receiver, 1, UINT(seconds * 1000), nullptr, ULONG(slack * 1000));
        }
    }
private:
    HWND receiver = nullptr;
    HANDLE smooth = nullptr;
    bool isSmooth = false, isLazy = false;
};

class App {
public:
    HWND window = nullptr;                      // never shown: owns the menu, the tray icon and the messages

    bool start(HINSTANCE);
    LRESULT handle(UINT, WPARAM, LPARAM);
    LRESULT handleTouch(UINT, WPARAM, LPARAM);
    void foregroundChanged();
    void showSettings() { SettingsWindow::show(settings, [this] { applySettings(); tick(); }); }
    void finish();
    void pair(const std::string &code) { post.pair(code); }

private:
    Settings settings;
    std::unique_ptr<Ghost> ghost;
    Renderer renderer;
    Alarm alarm;
    HWND view = nullptr, touch = nullptr;
    Picture picture, invisible;
    NOTIFYICONDATAW tray{};
    UINT taskbarCreated = 0;

    Post post;
    Bubble bubble;
    std::optional<Message> showing;             // the message Boo is bringing
    std::optional<Message> lastRead;            // the server has forgotten it, so only until Boo quits
    std::deque<std::wstring> notices;           // little things Boo says by itself
    double deliveryStarted = 0, noticeUntil = 0;

    double lastTick = 0, lastTouchMove = 0, lastFullScreenCheck = 0;
    Point scaledAt{-1e9, -1e9};
    bool displayOff = false, locked = false, disconnected = false, isHiding = false;
    bool ticking = false, menuOpen = false, savesPower = false, onBattery = false, finished = false;
    int mainHeight = 0;

    POINT shownAt{};                            // what the picture window currently shows
    BYTE shownAlpha = 0;
    RECT touchRect{};

    bool pressed = false, tracking = false;
    POINT pressedAt{}, lastMove{-32768, -32768}, lastClick{};
    DWORD lastClickTime = 0;
    int clickCount = 0;
    POINT cursor{};

    int nextTicket = 0;
    Ghost::Found waiting;

    Point flip(POINT p) const { return {double(p.x), double(mainHeight - p.y)}; }     // y up <-> y down
    POINT unflip(Point p) const { return {LONG(std::floor(p.x)), LONG(std::floor(mainHeight - p.y))}; }
    HMONITOR monitorHere() const { return MonitorFromPoint(unflip(ghost->position), MONITOR_DEFAULTTONEAREST); }
    std::vector<Screen> screens() const;
    Point mouse();
    void applySettings();
    void fitScale();
    void savePosition();
    void tick();
    void place();
    void placeTouch(bool force = false);
    void hideIfFullScreen();
    void raise();
    void displaysChanged();
    void addTrayIcon();
    void showMenu();
    void run(int command);
    void lookAround(Ghost::Found done);
    void release();
    void startPost();
    void deliver(Message m);
    void speak();
    void bubbleClicked();
    void writeMessage();
    void askForPairing();
    Point deliverySpot();
    std::wstring footerFor(const Message &m) const;
    RECT workArea() const;
};

App app;

std::vector<Screen> App::screens() const {
    struct Listing { int height; std::vector<Screen> found; } listing{mainHeight, {}};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
        auto &l = *reinterpret_cast<Listing *>(p);
        MONITORINFO info{sizeof info};
        if (GetMonitorInfoW(m, &info)) {
            auto up = [&](const RECT &r) { return Rect{double(r.left), double(l.height - r.bottom), double(r.right - r.left), double(r.bottom - r.top)}; };
            Screen s{up(info.rcMonitor), up(info.rcWork)};
            if (info.dwFlags & MONITORINFOF_PRIMARY) l.found.insert(l.found.begin(), s); else l.found.push_back(s);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&listing));
    return listing.found;
}

Point App::mouse() {
    POINT p;
    if (GetCursorPos(&p)) cursor = p;           // fails on the lock screen
    return flip(cursor);
}

bool App::start(HINSTANCE instance) {
    WNDCLASSEXW c{sizeof c};
    c.hInstance = instance;
    c.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    c.lpszClassName = mainClass;
    c.lpfnWndProc = [](HWND w, UINT m, WPARAM wp, LPARAM lp) {
        return w == app.window ? app.handle(m, wp, lp) : DefWindowProcW(w, m, wp, lp);
    };
    RegisterClassExW(&c);
    c.lpszClassName = L"BooTouch";
    c.lpfnWndProc = [](HWND w, UINT m, WPARAM wp, LPARAM lp) {
        return w == app.touch ? app.handleTouch(m, wp, lp) : DefWindowProcW(w, m, wp, lp);
    };
    RegisterClassExW(&c);
    c.lpszClassName = L"BooPicture";
    c.lpfnWndProc = DefWindowProcW;
    RegisterClassExW(&c);

    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    mainHeight = GetSystemMetrics(SM_CYSCREEN);
    settings.load();
    auto all = screens();
    Rect area = all.empty() ? Rect{0, 0, 1200, 800} : all[0].visible;
    double unit = GetDpiForSystem() / 96.0;
    Point place{area.maxX() - 220 * unit, area.minY() + 140 * unit};
    if (settings.position) {
        // If its monitor is gone, start over instead of crawling in from nowhere.
        for (auto &s : all) if (s.frame.contains(*settings.position)) place = *settings.position;
    }
    ghost = std::make_unique<Ghost>(place, [this] { return screens(); }, unsigned(GetTickCount64() ^ GetCurrentProcessId() << 8));
    ghost->lookAround = [this](Ghost::Found done) { lookAround(std::move(done)); };
    applySettings();
    if (settings.home && settings.position && place == *settings.position) ghost->home = settings.home;

    window = CreateWindowExW(WS_EX_TOOLWINDOW, mainClass, Profile::title().c_str(), WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    const DWORD floating = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    view = CreateWindowExW(floating | WS_EX_TRANSPARENT, L"BooPicture", L"Boo", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    touch = CreateWindowExW(floating, L"BooTouch", L"Boo", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    if (!window || !view || !touch) return false;

    for (auto what : {&displayState, &powerSource, &batterySaver}) RegisterPowerSettingNotification(window, what, DEVICE_NOTIFY_WINDOW_HANDLE);
    WTSRegisterSessionNotification(window, NOTIFY_FOR_THIS_SESSION);
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                    [](HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) { app.foregroundChanged(); }, 0, 0, WINEVENT_OUTOFCONTEXT);
    addTrayIcon();
    OpenAtLogin::repair();

    lastTick = now();
    alarm.start(window);
    startPost();
    tick();
    if (!isHiding) {
        ShowWindow(view, SW_SHOWNOACTIVATE);
        ShowWindow(touch, SW_SHOWNOACTIVATE);
    }
    return true;
}

void App::applySettings() {
    fitScale();
    // These interrupt what the ghost is doing, so only touch them when they changed.
    if (ghost->follows() != settings.follows) ghost->setFollows(settings.follows);
    if (ghost->wanders() != settings.wanders) ghost->setWanders(settings.wanders);
    ghost->sideShare = settings.sideArea;
    ghost->weight = settings.weight;
    ghost->sleepAfter = settings.sleepAfterMinutes > 0 ? settings.sleepAfterMinutes * 60 : Ghost::forever;
    if (settings.napMinutes > 0) ghost->napLengths = {settings.napMinutes * 60.0, settings.napMinutes * 120.0};
    else ghost->napLengths.reset();
    ghost->sleepingOpacity = 1 - settings.sleepSeeThrough;
    ghost->gathersCobwebs = settings.cobwebs;
    ghost->nudgesAfterWaking = settings.nudges;
    lastFullScreenCheck = -1000;
}

/// Art pixels must be a whole number of screen pixels, or they come out uneven.
void App::fitScale() {
    scaledAt = ghost->position;
    UINT x = 96, y = 96;
    GetDpiForMonitor(monitorHere(), MDT_EFFECTIVE_DPI, &x, &y);
    double unit = x / 96.0, scale = std::max(1.0, std::round(settings.scale * unit));
    if (scale != ghost->scale || unit != ghost->unit) ghost->setScale(scale, unit);
}

void App::savePosition() {
    settings.position = ghost->position;
    settings.home = ghost->home;
    settings.save();
}

void App::finish() {
    if (finished || !ghost) return;
    finished = true;
    savePosition();
    post.stop();
    Shell_NotifyIconW(NIM_DELETE, &tray);
}

void App::tick() {
    if (ticking || finished || !touch) return;
    if (displayOff || locked || disconnected) { alarm.stop(); return; }
    ticking = true;
    double t = now();
    if (t - lastFullScreenCheck > 4) hideIfFullScreen();
    if (isHiding) {
        // Leaving full screen usually announces itself. Not every video player does, so look now and then.
        lastTick = t;
        alarm.set(5, 1);
        ticking = false;
        return;
    }
    double dt = std::min(std::max(t - lastTick, 0.001), 2.0);
    lastTick = t;
    bool buttonDown = false;
    for (int b : {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON}) buttonDown |= (GetAsyncKeyState(b) & 0x8000) != 0;

    ghost->tick(dt, mouse(), buttonDown);
    if (ghost->position != scaledAt) fitScale();                 // it may have crossed to another monitor
    speak();
    place();

    double wait = ghost->nextUpdate();
    // On battery 30 a second will do, except in your hand, where you'd notice.
    if (savesPower || (onBattery && !ghost->isHeld())) wait = std::max(wait, 1 / 30.0);
    // Count from when this tick began, so drawing time doesn't slow the animation down.
    alarm.set(std::max(0.001, wait - (now() - t)), wait * (onBattery || savesPower ? 0.3 : 0.15));
    ticking = false;
}

void App::place() {
    int s = int(ghost->scale), w = Canvas::width * s, h = Canvas::height * s;
    int left = int(std::round(ghost->position.x - Canvas::anchorX * s));
    int bottom = int(std::round(ghost->position.y - Canvas::anchorY * s));
    POINT at{left, mainHeight - bottom - h};
    BYTE alpha = BYTE(std::round(ghost->opacity() * 255));

    bool resized = picture.w != w || picture.h != h;
    if (!picture.resize(w, h)) return;
    Renderer::Area part{};
    bool redrawn = renderer.refresh(*ghost, part);
    if (resized) part = {0, 0, Canvas::width, Canvas::height};
    if (redrawn || resized) {
        // Scale up only what changed: often just the eyes.
        for (int y = part.top; y < part.bottom; y++) {
            uint32_t *row = picture.bits + y * s * w + part.left * s, *out = row;
            for (int x = part.left; x < part.right; x++) out = std::fill_n(out, s, renderer.pixels[y * Canvas::width + x]);
            for (int i = 1; i < s; i++) std::copy_n(row, (part.right - part.left) * s, row + i * w);
        }
    }
    if (redrawn || resized || alpha != shownAlpha) {
        if (picture.showIn(view, at, alpha)) { shownAt = at; shownAlpha = alpha; }
    } else if (at.x != shownAt.x || at.y != shownAt.y) {
        SetWindowPos(view, nullptr, at.x, at.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        shownAt = at;
    }
    if (bubble.isOpen()) {
        Rect body = ghost->bodyRect();
        POINT corner = unflip({body.minX(), body.maxY()});
        bubble.place({corner.x, corner.y, corner.x + int(body.w), corner.y + int(body.h)}, workArea(), s, ghost->unit);
    }
    placeTouch();
}

void App::placeTouch(bool force) {
    // While held it already has the mouse, and while moving a slightly late one is fine.
    double t = now();
    if (ghost->isHeld() || pressed) return;
    if (!force && ghost->nextUpdate() <= 0.034 && t - lastTouchMove <= 0.1) return;
    lastTouchMove = t;
    Rect body = ghost->bodyRect();
    int w = int(body.w), h = int(body.h), x = int(std::round(body.x)), y = mainHeight - int(std::round(body.y)) - h;
    RECT r{x, y, x + w, y + h};
    if (EqualRect(&r, &touchRect)) return;
    if (invisible.w != w || invisible.h != h) {
        if (!invisible.resize(w, h)) return;
        std::fill_n(invisible.bits, w * h, 0x01000000u);        // fully transparent would let clicks through
        invisible.showIn(touch, {x, y}, 255);
    } else {
        SetWindowPos(touch, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    touchRect = r;
}

void App::hideIfFullScreen() {
    lastFullScreenCheck = now();
    bool hide = settings.hidesInFullScreen && !ghost->isHeld() && Surroundings::isFullScreen(monitorHere());
    if (hide == isHiding) return;
    isHiding = hide;
    for (HWND w : {view, touch}) ShowWindow(w, hide ? SW_HIDE : SW_SHOWNOACTIVATE);
    bubble.setHidden(hide);
    if (!hide) raise();
}

/// Other always-on-top windows may have come up since.
void App::raise() {
    if (isHiding || menuOpen) return;
    for (HWND w : {view, touch, bubble.window()}) if (w) SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void App::foregroundChanged() {
    if (finished || !ghost) return;
    hideIfFullScreen();
    raise();
    tick();
}

void App::displaysChanged() {
    int height = GetSystemMetrics(SM_CYSCREEN), grown = height - mainHeight;
    mainHeight = height;
    if (grown) ghost->shiftVertically(grown);
    ghost->refreshScreens();
    if (MonitorFromPoint(unflip(ghost->position), MONITOR_DEFAULTTONULL) == nullptr && !ghost->isHeld()) {
        // Its monitor is gone. The nearest one is home now.
        MONITORINFO info{sizeof info};
        GetMonitorInfoW(monitorHere(), &info);
        const RECT &r = info.rcWork;
        POINT p = unflip(ghost->position);
        ghost->position = flip({std::clamp(p.x, r.left, r.right), std::clamp(p.y, r.top, r.bottom)});
        ghost->home.reset();
    }
    lastFullScreenCheck = -1000;
    SetRectEmpty(&touchRect);
    tick();
}

// MARK: Nudging

void App::lookAround(Ghost::Found done) {
    waiting = std::move(done);
    Surroundings::look(window, wmFound, ++nextTicket, settings.seesInside, ghost->unit, unsigned(GetTickCount64()));
}

// MARK: The mouse

void App::release() {
    pressed = false;
    if (GetCapture() == touch) ReleaseCapture();
}

LRESULT App::handleTouch(UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;                 // never take focus
    case WM_MOUSEMOVE: {
        if (!tracking) {
            TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, touch, 0};
            tracking = TrackMouseEvent(&e);
        }
        POINT p;
        if (!GetCursorPos(&p) || (p.x == lastMove.x && p.y == lastMove.y)) return 0;   // the window moved, not the mouse
        lastMove = p;
        if (pressed && !ghost->isHeld()) {
            if (std::hypot(p.x - pressedAt.x, p.y - pressedAt.y) > 4 * ghost->unit) {
                ghost->grab(flip(pressedAt));
                tick();
            }
        } else if (!pressed) {
            // Some mice report 1000 times a second. Boo looks 60 times at most.
            double since = now() - lastTick;
            if (since >= 1 / 60.0) tick();
            else if (!isHiding) alarm.set(1 / 60.0 - since, 0);
        }
        return 0;
    }
    case WM_MOUSELEAVE: tracking = false; tick(); return 0;
    case WM_LBUTTONDOWN: {
        GetCursorPos(&pressedAt);
        pressed = true;
        SetCapture(touch);
        // Windows calls every second click a double-click. The Mac counts 1, 2, 3, 4...
        DWORD t = DWORD(GetMessageTime());
        bool again = t - lastClickTime <= GetDoubleClickTime() && std::abs(pressedAt.x - lastClick.x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 &&
                     std::abs(pressedAt.y - lastClick.y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2;
        clickCount = again ? clickCount + 1 : 1;
        lastClickTime = t;
        lastClick = pressedAt;
        return 0;
    }
    case WM_LBUTTONUP:
        if (!pressed) return 0;
        release();
        if (ghost->isHeld()) {
            ghost->letGo();
            savePosition();
        } else if (clickCount == 2 && !ghost->isAsleep()) {
            ghost->twirl();
        } else {
            ghost->poke();
        }
        tick();
        return 0;
    case WM_CAPTURECHANGED:
        if (pressed) {                                           // something took the mouse away
            pressed = false;
            if (ghost->isHeld()) { ghost->letGo(); savePosition(); }
            tick();
        }
        return 0;
    case WM_RBUTTONUP: if (!pressed) showMenu(); return 0;
    }
    return DefWindowProcW(touch, m, wp, lp);
}

// MARK: Tray icon and menu

/// The ghost's head, cut out of the first idle frame.
HICON headIcon(int size) {
    BITMAPV5HEADER info{sizeof info};
    info.bV5Width = size;
    info.bV5Height = -size;
    info.bV5Planes = 1;
    info.bV5BitCount = 32;
    info.bV5Compression = BI_BITFIELDS;
    info.bV5RedMask = 0xff0000;
    info.bV5GreenMask = 0xff00;
    info.bV5BlueMask = 0xff;
    info.bV5AlphaMask = 0xff000000;
    void *memory = nullptr;
    HBITMAP color = CreateDIBSection(nullptr, reinterpret_cast<BITMAPINFO *>(&info), DIB_RGB_COLORS, &memory, nullptr, 0);
    if (!color) return nullptr;
    auto *out = static_cast<uint32_t *>(memory);
    double step = 20.0 / size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            double sum[4] = {};
            for (int j = int(y * step); j < 20 && j < (y + 1) * step; j++)
                for (int i = int(x * step); i < 20 && i < (x + 1) * step; i++) {
                    double share = (std::min(i + 1.0, (x + 1) * step) - std::max<double>(i, x * step)) *
                                   (std::min(j + 1.0, (y + 1) * step) - std::max<double>(j, y * step)) / (step * step);
                    uint32_t p = Sprites::idle.body(0, 17 + i, 9 + j);
                    for (int k = 0; k < 4; k++) sum[k] += share * ((p >> (8 * k)) & 255);
                }
            uint32_t p = 0;
            double alpha = sum[3];
            // Icons want colours that aren't premultiplied.
            for (int k = 0; k < 3; k++) p |= uint32_t(alpha > 0 ? std::min(255.0, sum[k] * 255 / alpha + 0.5) : 0) << (8 * k);
            out[y * size + x] = p | uint32_t(alpha + 0.5) << 24;
        }
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO icon{TRUE, 0, 0, mask, color};
    HICON result = CreateIconIndirect(&icon);
    DeleteObject(mask);
    DeleteObject(color);
    return result;
}

void App::addTrayIcon() {
    if (tray.hIcon) DestroyIcon(tray.hIcon);
    tray = {};
    tray.cbSize = sizeof tray;
    tray.hWnd = window;
    tray.uID = 1;
    tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    tray.uCallbackMessage = wmTray;
    tray.hIcon = headIcon(GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem()));
    wcsncpy(tray.szTip, Profile::title().c_str(), 100);
    if (!Shell_NotifyIconW(NIM_ADD, &tray)) Shell_NotifyIconW(NIM_MODIFY, &tray);
}

void App::showMenu() {
    if (menuOpen) return;
    POINT at;
    GetCursorPos(&at);
    HMENU sizes = CreatePopupMenu(), menu = CreatePopupMenu();
    auto tickIf = [](bool on) { return UINT(MF_STRING | (on ? MF_CHECKED : 0)); };
    AppendMenuW(sizes, MF_STRING, cmdSmall, L"Small");
    AppendMenuW(sizes, MF_STRING, cmdMedium, L"Medium");
    AppendMenuW(sizes, MF_STRING, cmdLarge, L"Large");
    CheckMenuRadioItem(sizes, cmdSmall, cmdLarge, cmdSmall + settings.scale - 2, MF_BYCOMMAND);
    if (post.state() != Post::State::alone) {
        AppendMenuW(menu, MF_STRING, cmdSend, L"Send a Message\u2026");
        if (lastRead && !showing) AppendMenuW(menu, MF_STRING, cmdAgain, L"Show Last Message");
    } else {
        AppendMenuW(menu, MF_STRING, cmdPair, L"Pair with Someone\u2026");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, cmdNudge, L"Nudge Something");
    AppendMenuW(menu, MF_STRING, cmdTwirl, L"Twirl");
    AppendMenuW(menu, MF_STRING, cmdSleep, ghost->isAsleep() ? L"Wake Up" : L"Go to Sleep");
    AppendMenuW(menu, MF_STRING, cmdCome, L"Come Here");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, tickIf(settings.follows), cmdFollow, L"Follow My Cursor");
    AppendMenuW(menu, tickIf(settings.wanders), cmdWander, L"Wander Around");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sizes), L"Size");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, cmdSettings, L"Settings\u2026");
    if (post.state() != Post::State::alone) AppendMenuW(menu, MF_STRING, cmdPair, L"Pairing\u2026");
    AppendMenuW(menu, MF_STRING, cmdQuit, L"Quit Boo");

    // The menu only closes on a click elsewhere if its owner is in front. Hand that back afterwards.
    HWND before = GetForegroundWindow();
    menuOpen = true;
    SetForegroundWindow(window);
    int command = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y, window, nullptr);
    PostMessageW(window, WM_NULL, 0, 0);
    menuOpen = false;
    DestroyMenu(menu);                                           // and its submenu
    if (GetForegroundWindow() == window && before && before != window && command != cmdSettings && command != cmdSend && command != cmdPair) SetForegroundWindow(before);
    raise();
    if (command) run(command);
}

void App::run(int command) {
    switch (command) {
    case cmdNudge: ghost->nudgeSomething(); break;
    case cmdTwirl: ghost->wake(); ghost->twirl(); break;
    case cmdSleep: if (ghost->isAsleep()) ghost->wake(); else ghost->sleep(); break;
    case cmdCome: ghost->come(mouse()); break;
    case cmdFollow: settings.follows = !settings.follows; break;
    case cmdWander: settings.wanders = !settings.wanders; break;
    case cmdSmall: case cmdMedium: case cmdLarge: settings.scale = command - cmdSmall + 2; break;
    case cmdSettings: return showSettings();
    case cmdQuit: DestroyWindow(window); return;
    case cmdSend: return writeMessage();
    case cmdPair: return askForPairing();
    case cmdAgain: if (lastRead && !showing) deliver(*lastRead); tick(); return;
    }
    if (command >= cmdFollow) {
        settings.save();
        applySettings();
        SettingsWindow::refresh();
    }
    tick();
}

// MARK: Messages

void App::startPost() {
    bubble.clicked = [this] { bubbleClicked(); };
    post.box.wasRead = [this](int count) {
        notices.push_back(count == 1 ? L"Your message was read" : L"Your messages were read");
        ghost->feel(Emote::heart);
    };
    post.box.refused = [this](const std::string &why) { notices.push_back(L"Your message didn\u2019t go through: " + wide(why)); };
    post.start(window, wmPost);
}

RECT App::workArea() const {
    MONITORINFO info{sizeof info};
    GetMonitorInfoW(monitorHere(), &info);
    return info.rcWork;
}

/// Out from its side of the screen being used, far enough to be noticed, short of the middle.
Point App::deliverySpot() {
    MONITORINFO info{sizeof info};
    GetMonitorInfoW(MonitorFromPoint(unflip(mouse()), MONITOR_DEFAULTTONEAREST), &info);
    const RECT &a = info.rcWork;
    double width = a.right - a.left, middle = (a.left + a.right) / 2.0;
    double x = middle + (ghost->position.x < middle ? -0.25 : 0.25) * width;
    return {x, mainHeight - (a.top + (a.bottom - a.top) * 0.45)};
}

void App::deliver(Message m) {
    showing = std::move(m);
    deliveryStarted = now();
    bubble.close();                                              // a notice can wait
    noticeUntil = 0;
    ghost->deliver(deliverySpot());
}

std::wstring App::footerFor(const Message &m) const {
    std::wstring s;
    if (m.at > 0) {
        ULARGE_INTEGER t;
        t.QuadPart = ULONGLONG(m.at) * 10000 + 116444736000000000ull;
        FILETIME f{t.LowPart, t.HighPart};
        SYSTEMTIME utc, local, today;
        wchar_t part[80];
        if (FileTimeToSystemTime(&f, &utc) && SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) {
            GetLocalTime(&today);
            bool isToday = local.wDay == today.wDay && local.wMonth == today.wMonth && local.wYear == today.wYear;
            if (!isToday && GetDateFormatEx(nullptr, 0, &local, L"d MMM", part, 80, nullptr)) s += part + std::wstring(L", ");
            if (GetTimeFormatEx(nullptr, TIME_NOSECONDS, &local, nullptr, part, 80)) s += part;
            s += L"  \u00b7  ";
        }
    }
    s += L"Click to close";
    size_t more = 0;
    for (auto &other : post.box.inbox) more += other.id != m.id;
    if (more) s += L"  \u00b7  " + std::to_wstring(more) + L" more";
    return s;
}

/// Decides what Boo says now, if anything. Called on every tick, so never during full screen.
void App::speak() {
    double t = now();
    if (showing) {
        // Read on another computer, or paired with someone else.
        bool known = lastRead && lastRead->id == showing->id;
        for (auto &m : post.box.inbox) known |= m.id == showing->id;
        if (!known) { showing.reset(); bubble.close(); ghost->delivered(); }
    }
    if (!showing && !post.box.inbox.empty()) deliver(post.box.inbox.front());
    if (showing) {
        if (bubble.isOpen()) bubble.setFooter(footerFor(*showing));
        else if (ghost->hasArrived() || t - deliveryStarted > 6)
            bubble.show(showing->text.empty() ? L"(an animation this Boo doesn\u2019t know yet)" : wide(showing->text), footerFor(*showing));
        return;
    }
    if (bubble.isOpen() && t > noticeUntil) bubble.close();
    if (!bubble.isOpen() && !notices.empty()) {
        bubble.show(notices.front(), L"Boo");
        notices.pop_front();
        noticeUntil = t + 5;
    }
}

void App::bubbleClicked() {
    if (showing) {
        lastRead = showing;
        showing.reset();
        bool again = true;
        for (auto &m : post.box.inbox) again &= m.id != lastRead->id;
        if (!again) post.box.markRead(lastRead->id);
        bubble.close();
        if (post.box.inbox.empty()) ghost->delivered();          // or stay for the next one
    } else {
        noticeUntil = 0;
        bubble.close();
    }
    tick();
}

void App::writeMessage() {
    Prompt::Request r;
    r.title = L"Send a Message";
    r.button = L"Send";
    r.multiline = true;
    r.status = [this] { return std::wstring(post.describe()); };
    r.done = [this](const std::wstring &text) {
        post.send(text);
        ghost->wake();
        ghost->poke();                                           // it took the message
        tick();
        return std::wstring();
    };
    Prompt::show(std::move(r));
}

void App::askForPairing() {
    Prompt::Request r;
    r.title = L"Pairing";
    r.note = L"Two Boos with the same code can send each other messages. Anyone who has the code can read and send them too, so share it only with your person. Empty it to stop.";
    r.button = L"Save";
    r.limit = 500;
    r.mayBeEmpty = true;
    r.start = wide(post.box.code);
    r.status = [this] { return std::wstring(post.state() == Post::State::connecting ? L"Not connected right now" : post.describe()); };
    r.done = [this](const std::wstring &code) {
        return std::wstring(post.pair(utf8(code)) ? L"" : L"That isn\u2019t a pairing code");
    };
    Prompt::show(std::move(r));
}

// MARK: Everything Windows tells us

LRESULT App::handle(UINT m, WPARAM wp, LPARAM lp) {
    if (m == taskbarCreated && m) { addTrayIcon(); return 0; }   // Explorer restarted
    switch (m) {
    case wmTick: case WM_TIMER: tick(); return 0;
    case wmTray:
        if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_RBUTTONUP) showMenu();
        return 0;
    case wmFound: {
        std::unique_ptr<std::vector<Spot>> spots(reinterpret_cast<std::vector<Spot> *>(lp));
        if (int(wp) != nextTicket || !waiting) return 0;
        std::vector<NudgeTarget> targets;
        for (auto &s : *spots) targets.push_back({flip(s.point), double(s.direction), [s] { return s.stillThere(); }});
        auto done = std::move(waiting);
        waiting = nullptr;
        done(std::move(targets));
        tick();
        return 0;
    }
    case wmShowSettings: showSettings(); return 0;
    case wmPost: post.handle(wp, lp); Prompt::refresh(); tick(); return 0;
    case WM_COMMAND: run(LOWORD(wp)); return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_POWERSETTINGCHANGE) {
            auto *s = reinterpret_cast<POWERBROADCAST_SETTING *>(lp);
            if (s->DataLength < sizeof(DWORD)) return TRUE;
            DWORD value = *reinterpret_cast<DWORD *>(s->Data);
            if (IsEqualGUID(s->PowerSetting, powerSource)) onBattery = value == 1;
            if (IsEqualGUID(s->PowerSetting, batterySaver)) savesPower = value != 0;
            if (IsEqualGUID(s->PowerSetting, displayState)) {
                bool wasOff = displayOff;                        // Windows also announces the state at the start
                displayOff = value == 0;
                if (wasOff && !displayOff) post.check();
                tick();
            }
        }
        if (wp == PBT_APMRESUMEAUTOMATIC) post.check();
        return TRUE;
    case WM_WTSSESSION_CHANGE:
        if (wp == WTS_SESSION_LOCK) locked = true;
        if (wp == WTS_SESSION_UNLOCK) locked = disconnected = false;
        if (wp == WTS_CONSOLE_DISCONNECT || wp == WTS_REMOTE_DISCONNECT) disconnected = true;
        if (wp == WTS_CONSOLE_CONNECT || wp == WTS_REMOTE_CONNECT) disconnected = false;
        tick();
        return 0;
    case WM_DISPLAYCHANGE: case WM_DPICHANGED: displaysChanged(); return 0;
    case WM_SETTINGCHANGE:
        if (wp == SPI_SETWORKAREA) displaysChanged();
        SettingsWindow::refresh();
        Prompt::refresh();
        return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION: if (wp) finish(); return 0;
    case WM_DESTROY: finish(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, m, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    // Only one Boo. Opening it again shows the settings, handy when the tray icon is tucked away.
    std::string pairWith;
    int count = 0;
    wchar_t **words = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; words && i + 1 < count; i++) {
        if (!wcscmp(words[i], L"--profile")) for (wchar_t *c = words[++i]; *c && Profile::name.size() < 30; c++) {
            if (iswalnum(*c) || *c == L' ' || *c == L'-') Profile::name += *c;       // it becomes a folder name
        } else if (!wcscmp(words[i], L"--pair")) pairWith = utf8(words[++i]);
    }
    LocalFree(words);
    CreateMutexW(nullptr, FALSE, (L"Local\\BooDesktopGhost" + Profile::name).c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(mainClass, Profile::title().c_str())) {
            DWORD process = 0;
            GetWindowThreadProcessId(other, &process);
            AllowSetForegroundWindow(process);
            PostMessageW(other, wmShowSettings, 0, 0);
        }
        return 0;
    }
    // Ask for the efficient cores at low speed. What Boo does is tiny, so it never needs more.
    PROCESS_POWER_THROTTLING_STATE eco{PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_EXECUTION_SPEED, PROCESS_POWER_THROTTLING_EXECUTION_SPEED};
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &eco, sizeof eco);
    // Let menus follow the dark theme. Not documented, so carry on without it if it isn't there.
    if (HMODULE theme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        OSVERSIONINFOW v{sizeof v};
        using GetVersion_t = LONG(WINAPI *)(OSVERSIONINFOW *);
        auto version = reinterpret_cast<GetVersion_t>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")));
        using SetMode_t = int(WINAPI *)(int);
        if (version && version(&v) == 0 && v.dwBuildNumber >= 18362)
            if (auto setMode = reinterpret_cast<SetMode_t>(reinterpret_cast<void *>(GetProcAddress(theme, MAKEINTRESOURCEA(135))))) setMode(1);
    }
    if (!app.start(instance)) return 1;
    if (!pairWith.empty()) app.pair(pairWith);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
