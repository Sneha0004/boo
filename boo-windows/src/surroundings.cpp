#include "surroundings.h"
#include <atomic>
#include <algorithm>
#include <cwchar>
#include <random>
#include <thread>
#include <dwmapi.h>
#include <objbase.h>
#include <oleauto.h>
#include <uiautomationclient.h>
#include <uiautomationcoreapi.h>

namespace {

struct Window {
    HWND handle;
    RECT frame;
    bool solid, dialog;
};

int width(const RECT &r) { return r.right - r.left; }
int height(const RECT &r) { return r.bottom - r.top; }
bool contains(const RECT &r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
bool contains(const RECT &a, const RECT &b) {
    return b.left >= a.left && b.right <= a.right && b.top >= a.top && b.bottom <= a.bottom;
}
bool intersects(const RECT &a, const RECT &b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

/// The part you can see. GetWindowRect includes invisible resize borders.
bool visibleFrame(HWND w, RECT &frame) {
    if (!IsWindow(w) || !IsWindowVisible(w) || IsIconic(w)) return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked) return false;
    if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof frame)) && width(frame) > 0) return true;
    return GetWindowRect(w, &frame);
}

bool belongsToShell(HWND w) {
    wchar_t name[64] = L"";
    GetClassNameW(w, name, 64);
    for (auto shell : {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"Windows.UI.Core.CoreWindow",
                       L"XamlExplorerHostIslandWindow", L"TopLevelWindowForOverflowXamlIsland", L"NotifyIconOverflowWindow"})
        if (!wcscmp(name, shell)) return true;
    return false;
}

/// Leaves out our own windows, the shell's, hidden ones and see-through overlays. Fills in the visible frame.
bool isOrdinary(HWND w, RECT &frame) {
    DWORD process = 0;
    GetWindowThreadProcessId(w, &process);
    LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (process == GetCurrentProcessId() || (ex & WS_EX_TRANSPARENT)) return false;
    if (ex & WS_EX_LAYERED) {
        BYTE alpha = 255;
        DWORD flags = 0;
        if (GetLayeredWindowAttributes(w, nullptr, &alpha, &flags) && (flags & LWA_ALPHA) && alpha < 26) return false;
        if ((ex & WS_EX_NOACTIVATE) && (ex & WS_EX_TOPMOST)) return false;         // an overlay, not a window
    }
    return visibleFrame(w, frame) && !belongsToShell(w);
}

struct Listing { double unit; std::vector<Window> windows; };

/// Ordinary windows and dialogs, frontmost first.
std::vector<Window> visibleWindows(double unit) {
    Listing listing{unit, {}};
    EnumWindows([](HWND w, LPARAM p) -> BOOL {
        auto &l = *reinterpret_cast<Listing *>(p);
        RECT f;
        if (!IsWindowVisible(w) || !isOrdinary(w, f)) return TRUE;
        if (width(f) <= 60 * l.unit || height(f) <= 40 * l.unit) return TRUE;
        LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
        wchar_t name[16] = L"";
        GetClassNameW(w, name, 16);
        bool dialog = !wcscmp(name, L"#32770") || GetWindow(w, GW_OWNER) || (width(f) < 640 * l.unit && height(f) < 420 * l.unit);
        // Floating windows can hide things, but aren't things to touch.
        l.windows.push_back({w, f, !(ex & WS_EX_TOPMOST), dialog});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&listing));
    return std::move(listing.windows);
}

/// True when nothing else covers this point of the window.
bool shows(const Window &w, int x, int y, const std::vector<Window> &windows) {
    for (auto &other : windows)
        if (contains(other.frame, x, y)) return other.handle == w.handle;
    return false;
}

void addEdges(std::vector<Spot> &spots, const Window &w, const std::vector<Window> &windows, std::mt19937 &rng) {
    const RECT &f = w.frame;
    int y = f.top + int(height(f) * std::uniform_real_distribution<double>(0.25, 0.75)(rng));
    Spot sides[] = {{{f.left, y}, 1, w.handle, f}, {{f.right, y}, -1, w.handle, f}};
    if (rng() & 1) std::swap(sides[0], sides[1]);
    for (auto &s : sides)
        if (shows(w, s.point.x + 3 * s.direction, y, windows)) spots.push_back(s);
}

// MARK: Buttons and text

template <class T> struct Com {
    T *p = nullptr;
    Com() = default;
    explicit Com(T *raw) : p(raw) {}
    Com(Com &&o) noexcept : p(o.p) { o.p = nullptr; }
    Com(const Com &) = delete;
    ~Com() { if (p) p->Release(); }
    T *operator->() const { return p; }
    explicit operator bool() const { return p; }
};

struct Thing { RECT frame; bool bothSides; };

/// The front window's buttons and text, by UI Automation. Never asks for names or values.
void addThings(std::vector<Spot> &spots, const Window &window, const std::vector<Window> &windows, double unit, std::mt19937 &rng) {
    Com<IUIAutomation> ui;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_IUIAutomation, reinterpret_cast<void **>(&ui.p))) &&
        FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_IUIAutomation, reinterpret_cast<void **>(&ui.p)))) return;
    {   // an app that has hung must not hang the ghost
        Com<IUIAutomation2> limits;
        if (SUCCEEDED(ui->QueryInterface(IID_IUIAutomation2, reinterpret_cast<void **>(&limits.p)))) {
            limits->put_ConnectionTimeout(250);
            limits->put_TransactionTimeout(250);
        }
    }
    Com<IUIAutomationCacheRequest> wanted;
    Com<IUIAutomationCondition> any;
    if (FAILED(ui->CreateCacheRequest(&wanted.p)) || !wanted || FAILED(ui->get_ControlViewCondition(&any.p)) || !any) return;
    wanted->AddProperty(UIA_ControlTypePropertyId);
    wanted->AddProperty(UIA_BoundingRectanglePropertyId);

    std::vector<Com<IUIAutomationElement>> queue(1);
    if (FAILED(ui->ElementFromHandleBuildCache(window.handle, wanted.p, &queue[0].p)) || !queue[0]) return;

    std::vector<Thing> sheets, found;
    ULONGLONG deadline = GetTickCount64() + 1200;
    for (size_t next = 0; next < queue.size() && next < 4000 && GetTickCount64() < deadline; next++) {
        RECT f{};
        CONTROLTYPEID type = 0;
        queue[next]->get_CachedBoundingRectangle(&f);
        queue[next]->get_CachedControlType(&type);
        bool empty = width(f) <= 0 || height(f) <= 0;
        if (!empty && !intersects(f, window.frame)) continue;

        Com<IUIAutomationElementArray> children;
        if (SUCCEEDED(queue[next]->FindAllBuildCache(TreeScope_Children, any.p, wanted.p, &children.p)) && children) {
            int count = 0;
            children->get_Length(&count);
            for (int i = 0; i < count && queue.size() < 4000; i++) {
                Com<IUIAutomationElement> child;
                if (SUCCEEDED(children->GetElement(i, &child.p)) && child) queue.push_back(std::move(child));
            }
        }
        if (next == 0 || empty || !contains(window.frame, f)) continue;
        if (type == UIA_WindowControlTypeId) {
            sheets.push_back({f, true});
        } else if (width(f) >= 20 * unit && width(f) <= 700 * unit && height(f) >= 10 * unit && height(f) <= 260 * unit) {
            switch (type) {
            case UIA_ButtonControlTypeId: case UIA_EditControlTypeId: case UIA_ComboBoxControlTypeId:
            case UIA_CheckBoxControlTypeId: case UIA_ImageControlTypeId: case UIA_RadioButtonControlTypeId:
            case UIA_SplitButtonControlTypeId:
                found.push_back({f, true});
                break;
            // Text often has empty space after it, so only its left side is safe to touch.
            case UIA_TextControlTypeId: case UIA_HyperlinkControlTypeId: case UIA_DocumentControlTypeId:
                found.push_back({f, false});
                break;
            }
        }
    }

    std::shuffle(found.begin(), found.end(), rng);
    sheets.insert(sheets.end(), found.begin(), found.end());
    if (sheets.size() > 60) sheets.resize(60);
    size_t enough = spots.size() + 6;
    deadline = GetTickCount64() + 1200;
    for (auto &thing : sheets) {
        if (spots.size() >= enough || GetTickCount64() > deadline) break;
        const RECT &f = thing.frame;
        int direction = thing.bothSides && (rng() & 1) ? -1 : 1;
        POINT at{direction > 0 ? f.left : f.right, (f.top + f.bottom) / 2};
        POINT inside{at.x + 4 * direction, at.y};
        if (!shows(window, inside.x, inside.y, windows)) continue;
        // Scrolled-away things still report a position, so ask what is really there.
        Com<IUIAutomationElement> top;
        RECT t{};
        if (FAILED(ui->ElementFromPointBuildCache(inside, wanted.p, &top.p)) || !top ||
            FAILED(top->get_CachedBoundingRectangle(&t)) || width(t) <= 0) continue;
        RECT loose{f.left - 3, f.top - 3, f.right + 3, f.bottom + 3};
        if (contains(loose, t)) spots.push_back({at, direction, window.handle, window.frame});
    }
}

std::atomic<bool> busyInside{false};

} // namespace

bool Spot::stillThere() const {
    RECT now;
    return visibleFrame(window, now) && EqualRect(&now, &windowFrame);
}

void Surroundings::look(HWND receiver, UINT message, int ticket, bool insideWindows, double unit, unsigned seed) {
    HWND front = GetForegroundWindow();
    std::thread([=] {
        std::mt19937 rng(seed);
        auto windows = visibleWindows(unit);
        auto spots = std::make_unique<std::vector<Spot>>();
        for (auto &w : windows) if (w.solid && w.dialog) addEdges(*spots, w, windows, rng);

        // One look inside at a time. If an app is that slow, make do with the edges.
        if (insideWindows && !windows.empty() && !busyInside.exchange(true)) {
            auto it = std::find_if(windows.begin(), windows.end(), [&](const Window &w) { return w.handle == front; });
            if (it == windows.end()) it = std::find_if(windows.begin(), windows.end(), [](const Window &w) { return w.solid; });
            if (it != windows.end() && SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
                addThings(*spots, *it, windows, unit, rng);
                CoUninitialize();
            }
            busyInside = false;
        }

        std::vector<Spot> others;
        for (auto &w : windows) if (w.solid && !w.dialog) addEdges(others, w, windows, rng);
        std::shuffle(others.begin(), others.end(), rng);
        spots->insert(spots->end(), others.begin(), others.end());
        if (PostMessageW(receiver, message, ticket, reinterpret_cast<LPARAM>(spots.get()))) spots.release();
    }).detach();
}

/// Goes by the frontmost big window. One that is merely maximised doesn't count.
/// Asked every few seconds, so it puts the cheap questions first and stops at the first big window.
bool Surroundings::isFullScreen(HMONITOR monitor) {
    MONITORINFO info{sizeof info};
    if (!GetMonitorInfoW(monitor, &info)) return false;
    struct Search { RECT screen; bool full; } search{info.rcMonitor, false};
    EnumWindows([](HWND w, LPARAM p) -> BOOL {
        auto &found = *reinterpret_cast<Search *>(p);
        const RECT &s = found.screen;
        RECT f, shown;
        if (!IsWindowVisible(w) || !GetWindowRect(w, &f) || !IntersectRect(&shown, &f, &s) ||
            double(width(shown)) * height(shown) <= 0.5 * width(s) * height(s)) return TRUE;
        if (!isOrdinary(w, f)) return TRUE;
        bool maximised = IsZoomed(w) && (GetWindowLongPtrW(w, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
        found.full = !maximised && f.left <= s.left + 1 && f.right >= s.right - 1 && f.top <= s.top + 1 && f.bottom >= s.bottom - 1;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.full;
}
