#include "settings.h"
#include "profile.h"
#include "theme.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <dwmapi.h>
#include <shlobj.h>

// MARK: Saving

std::wstring Profile::folder() {
    wchar_t *path = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path))) result = std::wstring(path) + L"\\" + Profile::title();
    CoTaskMemFree(path);
    return result;
}

/// What follows "name": in our own flat JSON file, or null.
static const char *valueOf(const std::string &json, const char *name) {
    size_t at = json.find("\"" + std::string(name) + "\"");
    if (at == std::string::npos || (at = json.find(':', at)) == std::string::npos) return nullptr;
    at = json.find_first_not_of(" \t\r\n", at + 1);
    return at == std::string::npos ? nullptr : json.c_str() + at;
}


void Settings::load() {
    std::string json;
    if (FILE *f = _wfopen((Profile::folder() + L"\\settings.json").c_str(), L"rb")) {
        char buffer[4096];
        json.assign(buffer, fread(buffer, 1, sizeof buffer, f));
        fclose(f);
    }
    auto number = [&](const char *n, auto &v, double lo, double hi) {
        if (auto s = valueOf(json, n)) v = std::remove_reference_t<decltype(v)>(limited(atof(s), lo, hi));
    };
    auto flag = [&](const char *n, bool &v) { if (auto s = valueOf(json, n)) v = *s == 't'; };
    auto point = [&](const char *n, std::optional<Point> &v) {
        Point p;
        auto s = valueOf(json, n);
        if (s && sscanf(s, "[%lf ,%lf", &p.x, &p.y) == 2 && std::fabs(p.x) < 1e6 && std::fabs(p.y) < 1e6) v = p;
    };
    number("scale", scale, 2, 4);
    number("weight", weight, 0.5, 3);
    number("sideArea", sideArea, 0.05, 0.5);
    number("sleepAfterMinutes", sleepAfterMinutes, 0, 1440);
    number("napMinutes", napMinutes, 0, 1440);
    number("sleepSeeThrough", sleepSeeThrough, 0, 0.8);
    flag("hidesInFullScreen", hidesInFullScreen);
    flag("follows", follows);
    flag("wanders", wanders);
    flag("cobwebs", cobwebs);
    flag("nudges", nudges);
    flag("seesInside", seesInside);
    point("position", position);
    point("home", home);
}

void Settings::save() const {
    auto dir = Profile::folder();
    if (dir.empty()) return;
    CreateDirectoryW(dir.c_str(), nullptr);
    auto path = dir + L"\\settings.json", fresh = path + L".new";
    FILE *f = _wfopen(fresh.c_str(), L"wb");
    if (!f) return;
    auto yes = [](bool b) { return b ? "true" : "false"; };
    auto point = [](const std::optional<Point> &p) {
        char s[80] = "null";
        if (p) snprintf(s, sizeof s, "[%.2f, %.2f]", p->x, p->y);
        return std::string(s);
    };
    fprintf(f, "{\n  \"scale\": %d,\n  \"weight\": %.2f,\n  \"hidesInFullScreen\": %s,\n  \"follows\": %s,\n  \"wanders\": %s,\n"
               "  \"sideArea\": %.2f,\n  \"sleepAfterMinutes\": %d,\n  \"napMinutes\": %d,\n  \"sleepSeeThrough\": %.2f,\n"
               "  \"cobwebs\": %s,\n  \"nudges\": %s,\n  \"seesInside\": %s,\n  \"position\": %s,\n  \"home\": %s\n}\n",
            scale, weight, yes(hidesInFullScreen), yes(follows), yes(wanders), sideArea, sleepAfterMinutes, napMinutes,
            sleepSeeThrough, yes(cobwebs), yes(nudges), yes(seesInside), point(position).c_str(), point(home).c_str());
    bool ok = !ferror(f);
    if (fclose(f) == 0 && ok) MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

// MARK: Open at login

static const wchar_t runKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t approvedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

static std::wstring command() {
    wchar_t path[1024];
    DWORD n = GetModuleFileNameW(nullptr, path, 1024);
    return L"\"" + std::wstring(path, n) + L"\"" + (Profile::name.empty() ? L"" : L" --profile \"" + Profile::name + L"\"");
}

static bool writeCommand() {
    auto c = command();
    return RegSetKeyValueW(HKEY_CURRENT_USER, runKey, Profile::title().c_str(), REG_SZ, c.c_str(), DWORD((c.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool OpenAtLogin::isOn() {
    if (RegGetValueW(HKEY_CURRENT_USER, runKey, Profile::title().c_str(), RRF_RT_REG_SZ, nullptr, nullptr, nullptr) != ERROR_SUCCESS) return false;
    BYTE state[64];
    DWORD size = sizeof state;
    // Task Manager switches an entry off here, without removing it: odd means off.
    return RegGetValueW(HKEY_CURRENT_USER, approvedKey, Profile::title().c_str(), RRF_RT_REG_BINARY, nullptr, state, &size) != ERROR_SUCCESS ||
           size == 0 || !(state[0] & 1);
}

bool OpenAtLogin::set(bool on) {
    if (!on) return RegDeleteKeyValueW(HKEY_CURRENT_USER, runKey, Profile::title().c_str()) == ERROR_SUCCESS;
    RegDeleteKeyValueW(HKEY_CURRENT_USER, approvedKey, Profile::title().c_str());
    return writeCommand();
}

void OpenAtLogin::repair() {
    if (RegGetValueW(HKEY_CURRENT_USER, runKey, Profile::title().c_str(), RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS) writeCommand();
}

// MARK: The window. Built on demand and thrown away on close, so it costs nothing the rest of the time.

namespace {

enum class Kind { segments, slider, toggle, choice };
struct Row {
    Kind kind;
    const wchar_t *label;
    bool *flag = nullptr;                      // toggle; none for "Open at login"
    double *amount = nullptr;                  // slider
    double lo = 0, hi = 1;
    int *number = nullptr;                     // segments and choice
    std::vector<std::pair<int, const wchar_t *>> options;
    std::function<bool()> enabled = [] { return true; };
    bool lightHeavy = false;
    RECT area{};
};
struct Section { const wchar_t *title; std::vector<int> rows; const wchar_t *note; int column; RECT card{}, titleArea{}, noteArea{}; };

struct Panel {
    HWND window = nullptr;
    Settings *s = nullptr;
    std::function<void()> changed;
    std::vector<Row> rows;
    std::vector<Section> sections;
    HFONT text = nullptr, bold = nullptr, fine = nullptr;
    double unit = 1;
    bool dark = false, showsFocus = false, unsaved = false;
    bool login = false, loginFailed = false;
    int focus = 0, dragging = -1;
    int px(double v) const { return int(std::round(v * unit)); }
};
Panel *panel = nullptr;

void build(Panel &p) {
    Settings &s = *p.s;
    auto add = [&](Row r) { p.rows.push_back(std::move(r)); return int(p.rows.size()) - 1; };
    auto toggle = [&](const wchar_t *label, bool *flag, std::function<bool()> on = [] { return true; }) {
        Row r{Kind::toggle, label}; r.flag = flag; r.enabled = std::move(on); return add(std::move(r));
    };
    auto slider = [&](const wchar_t *label, double *v, double lo, double hi, std::function<bool()> on = [] { return true; }) {
        Row r{Kind::slider, label}; r.amount = v; r.lo = lo; r.hi = hi; r.enabled = std::move(on); return add(std::move(r));
    };
    auto choice = [&](Kind k, const wchar_t *label, int *v, std::vector<std::pair<int, const wchar_t *>> o,
                      std::function<bool()> on = [] { return true; }) {
        Row r{k, label}; r.number = v; r.options = std::move(o); r.enabled = std::move(on); return add(std::move(r));
    };
    auto sleeps = [&s] { return s.sleepAfterMinutes != 0; };

    int size = choice(Kind::segments, L"Size", &s.scale, {{2, L"Small"}, {3, L"Medium"}, {4, L"Large"}});
    int weight = slider(L"Weight", &s.weight, 0.5, 3);
    p.rows[weight].lightHeavy = true;
    int hides = toggle(L"Hide in full screen", &s.hidesInFullScreen), login = toggle(L"Open at login", nullptr);
    p.sections.push_back({L"Boo", {size, weight, hides, login}, nullptr, 0});

    int follow = toggle(L"Follow my cursor", &s.follows), wander = toggle(L"Wander around", &s.wanders, [&s] { return !s.follows; });
    int side = slider(L"Area on each side", &s.sideArea, 0.05, 0.5, [&s] { return !s.follows && s.wanders; });
    p.sections.push_back({L"Moving around", {follow, wander, side},
                          L"Boo mostly keeps to this much of the screen on the left and right. Drag it anywhere else and it stays around there.", 0});

    int after = choice(Kind::choice, L"Fall asleep after", &s.sleepAfterMinutes,
                       {{1, L"1 minute"}, {5, L"5 minutes"}, {10, L"10 minutes"}, {15, L"15 minutes"}, {30, L"30 minutes"}, {0, L"Never"}});
    int nap = choice(Kind::choice, L"Wake up after", &s.napMinutes,
                     {{2, L"2\u20134 minutes"}, {5, L"5\u201310 minutes"}, {10, L"10\u201320 minutes"}, {20, L"20\u201340 minutes"}, {0, L"Only when I wake it"}}, sleeps);
    int see = slider(L"See-through while asleep", &s.sleepSeeThrough, 0, 0.8, sleeps), webs = toggle(L"Gather cobwebs", &s.cobwebs, sleeps);
    p.sections.push_back({L"When ignored", {after, nap, see, webs}, nullptr, 1});

    int nudge = toggle(L"Nudge something after waking up", &s.nudges), inside = toggle(L"Buttons and text", &s.seesInside);
    p.sections.push_back({L"Nudging", {nudge, inside},
                          L"With this off, Boo nudges only windows and the edge of the screen. It sees where buttons and text are, not what they say.", 1});
}

void makeFonts(Panel &p) {
    for (HFONT f : {p.text, p.bold, p.fine}) if (f) DeleteObject(f);
    auto font = [&](double size, int weight) {
        return CreateFontW(-p.px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    };
    p.text = font(14, FW_NORMAL);
    p.bold = font(14, FW_SEMIBOLD);
    p.fine = font(12, FW_NORMAL);
}

/// Places everything and returns the size it needs.
SIZE layout(Panel &p) {
    const int margin = p.px(24), gap = p.px(20), wide = p.px(372), row = p.px(44);
    int bottom[2] = {p.px(16), p.px(16)};
    HDC dc = GetDC(p.window);
    HGDIOBJ old = SelectObject(dc, p.fine);
    for (auto &s : p.sections) {
        int x = margin + s.column * (wide + gap), y = bottom[s.column];
        s.titleArea = {x + p.px(2), y, x + wide, y + p.px(34)};
        y += p.px(34);
        s.card = {x, y, x + wide, y + row * int(s.rows.size())};
        for (int r : s.rows) { p.rows[r].area = {x, y, x + wide, y + row}; y += row; }
        if (s.note) {
            s.noteArea = {x + p.px(2), y + p.px(8), x + wide - p.px(2), y + p.px(8)};
            DrawTextW(dc, s.note, -1, &s.noteArea, DT_WORDBREAK | DT_CALCRECT);
            s.noteArea.right = x + wide;                 // a pixel too few would clip the last letter
            y = s.noteArea.bottom;
        }
        bottom[s.column] = y + p.px(12);
    }
    SelectObject(dc, old);
    ReleaseDC(p.window, dc);
    return {2 * margin + 2 * wide + gap, std::max(bottom[0], bottom[1]) + p.px(12)};
}

bool isOn(const Panel &p, const Row &r) { return r.flag ? *r.flag : p.login; }

RECT segmentArea(const Panel &p, const Row &r, int i) {
    int each = p.px(72), right = r.area.right - p.px(14), top = (r.area.top + r.area.bottom) / 2 - p.px(14);
    int left = right - each * int(r.options.size()) + each * i;
    return {left, top, left + each, top + p.px(28)};
}
/// From the middle of the knob at the lowest value to the middle at the highest.
std::pair<int, int> sliderTrack(const Panel &p, const Row &r) {
    int right = r.area.right - p.px(66), left = right - p.px(124);
    return r.lightHeavy ? std::pair{left - p.px(24), right - p.px(48)} : std::pair{left, right};
}

void paint(Panel &p, HDC target) {
    RECT all;
    GetClientRect(p.window, &all);
    if (all.right <= 0 || all.bottom <= 0) return;
    const Theme &t = p.dark ? darkTheme : lightTheme;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), all.right, -all.bottom, 1, 32, BI_RGB};
    void *bits = nullptr;
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) { DeleteDC(dc); return; }
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap), oldFont = SelectObject(dc, p.text);
    Painter a{static_cast<uint32_t *>(bits), all.right, all.bottom};
    HBRUSH back = CreateSolidBrush(t.back);
    FillRect(dc, &all, back);
    DeleteObject(back);
    GdiFlush();

    // All shapes first, then all text, so the two ways of drawing don't take turns.
    for (auto &s : p.sections) {
        const RECT &c = s.card;
        a.round(c.left, c.top, c.right - c.left, c.bottom - c.top, p.px(8), t.border);
        a.round(c.left + 1, c.top + 1, c.right - c.left - 2, c.bottom - c.top - 2, p.px(8) - 1, t.card);
        for (size_t i = 1; i < s.rows.size(); i++)
            a.round(c.left + p.px(14), p.rows[s.rows[i]].area.top, c.right - c.left - p.px(28), 1, 0, t.border);
    }
    for (size_t i = 0; i < p.rows.size(); i++) {
        Row &r = p.rows[i];
        double strength = r.enabled() ? 1 : 0.4;
        COLORREF accent = blend(t.card, t.accent, strength), track = blend(t.card, t.track, strength), knob = blend(t.card, t.knob, strength);
        double mid = (r.area.top + r.area.bottom) / 2.0, u = p.unit;
        if (p.showsFocus && int(i) == p.focus) {
            a.round(r.area.left + 3 * u, r.area.top + 3 * u, r.area.right - r.area.left - 6 * u, r.area.bottom - r.area.top - 6 * u, 6 * u, t.accent);
            a.round(r.area.left + 5 * u, r.area.top + 5 * u, r.area.right - r.area.left - 10 * u, r.area.bottom - r.area.top - 10 * u, 4 * u, t.card);
        }
        if (r.kind == Kind::toggle) {
            bool on = isOn(p, r);
            double x = r.area.right - 14 * u - 40 * u;
            a.round(x, mid - 10 * u, 40 * u, 20 * u, 10 * u, on ? accent : track);
            a.round(x + (on ? 23 : 3) * u, mid - 7 * u, 14 * u, 14 * u, 7 * u, knob);
        } else if (r.kind == Kind::slider) {
            auto [left, right] = sliderTrack(p, r);
            double at = left + (right - left) * limited((*r.amount - r.lo) / (r.hi - r.lo), 0, 1);
            a.round(left - 2 * u, mid - 2 * u, right - left + 4 * u, 4 * u, 2 * u, track);
            a.round(left - 2 * u, mid - 2 * u, at - left + 4 * u, 4 * u, 2 * u, accent);
            a.round(at - 9 * u, mid - 9 * u, 18 * u, 18 * u, 9 * u, blend(t.card, t.border, strength));
            a.round(at - 8 * u, mid - 8 * u, 16 * u, 16 * u, 8 * u, knob);
            a.round(at - 4.5 * u, mid - 4.5 * u, 9 * u, 9 * u, 4.5 * u, accent);
        } else if (r.kind == Kind::segments) {
            RECT first = segmentArea(p, r, 0), last = segmentArea(p, r, int(r.options.size()) - 1);
            a.round(first.left, first.top, last.right - first.left, first.bottom - first.top, 6 * u, t.segment);
            for (size_t k = 0; k < r.options.size(); k++)
                if (r.options[k].first == *r.number) {
                    RECT f = segmentArea(p, r, int(k));
                    a.round(f.left + 2 * u, f.top + 2 * u, f.right - f.left - 4 * u, f.bottom - f.top - 4 * u, 5 * u, t.accent);
                }
        } else {
            // two little chevrons
            double x = r.area.right - 21 * u;
            for (int k = 0; k <= 8; k++) {
                double off = k * 0.5 * u;
                a.round(x - off - 0.8 * u, mid - 6.5 * u + off * 0.9, 1.6 * u, 1.6 * u, u, blend(t.card, t.dim, strength));
                a.round(x + off - 0.8 * u, mid - 6.5 * u + off * 0.9, 1.6 * u, 1.6 * u, u, blend(t.card, t.dim, strength));
                a.round(x - off - 0.8 * u, mid + 5 * u - off * 0.9, 1.6 * u, 1.6 * u, u, blend(t.card, t.dim, strength));
                a.round(x + off - 0.8 * u, mid + 5 * u - off * 0.9, 1.6 * u, 1.6 * u, u, blend(t.card, t.dim, strength));
            }
        }
    }

    SetBkMode(dc, TRANSPARENT);
    auto write = [&](const wchar_t *s, RECT where, HFONT font, COLORREF c, UINT how) {
        SelectObject(dc, font);
        SetTextColor(dc, c);
        DrawTextW(dc, s, -1, &where, how | DT_NOPREFIX);
    };
    const UINT line = DT_SINGLELINE | DT_VCENTER;
    for (auto &s : p.sections) {
        write(s.title, s.titleArea, p.bold, t.text, line);
        if (s.note) write(s.note, s.noteArea, p.fine, t.dim, DT_WORDBREAK);
    }
    for (auto &r : p.rows) {
        double strength = r.enabled() ? 1 : 0.4;
        COLORREF text = blend(t.card, t.text, strength), dim = blend(t.card, t.dim, strength);
        RECT where = r.area;
        where.left += p.px(14);
        where.right -= p.px(14);
        bool failed = r.kind == Kind::toggle && !r.flag && p.loginFailed;
        write(failed ? L"Open at login (Windows said no)" : r.label, where, p.text, text, line);
        if (r.kind == Kind::slider) {
            wchar_t percent[16];
            swprintf(percent, 16, L"%d%%", int(std::round(*r.amount * 100)));
            write(percent, where, p.text, dim, line | DT_RIGHT);
            if (r.lightHeavy) {
                auto [left, right] = sliderTrack(p, r);
                write(L"Light", {left - p.px(60), where.top, left - p.px(13), where.bottom}, p.fine, dim, line | DT_RIGHT);
                write(L"Heavy", {right + p.px(13), where.top, right + p.px(60), where.bottom}, p.fine, dim, line);
            }
        } else if (r.kind == Kind::segments) {
            for (size_t k = 0; k < r.options.size(); k++)
                write(r.options[k].second, segmentArea(p, r, int(k)), p.text,
                      r.options[k].first == *r.number ? (p.dark ? RGB(24, 20, 40) : RGB(255, 255, 255)) : text, line | DT_CENTER);
        } else if (r.kind == Kind::choice) {
            RECT value = where;
            value.right -= p.px(18);
            const wchar_t *shown = nullptr;
            for (auto &o : r.options) if (o.first == *r.number) shown = o.second;
            wchar_t other[32];
            if (!shown) { swprintf(other, 32, L"%d minutes", *r.number); shown = other; }
            write(shown, value, p.text, text, line | DT_RIGHT);
        }
    }
    BitBlt(target, 0, 0, all.right, all.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

void applied(Panel &p) {
    p.unsaved = true;
    InvalidateRect(p.window, nullptr, FALSE);
    p.changed();
}
void keep(Panel &p) {
    if (p.unsaved) p.s->save();
    p.unsaved = false;
}

void flip(Panel &p, Row &r) {
    if (r.flag) {
        *r.flag = !*r.flag;
        applied(p);
        keep(p);
        return;
    }
    bool want = !p.login;
    p.loginFailed = !OpenAtLogin::set(want);
    p.login = OpenAtLogin::isOn();
    InvalidateRect(p.window, nullptr, FALSE);
}

void slideTo(Panel &p, Row &r, double value) {
    value = limited(std::round(value * 100) / 100, r.lo, r.hi);
    if (value == *r.amount) return;
    *r.amount = value;
    applied(p);
}

void pick(Panel &p, Row &r, int value) {
    if (value == *r.number) return;
    *r.number = value;
    applied(p);
    keep(p);
}

void openChoices(Panel &p, Row &r) {
    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < r.options.size(); i++)
        AppendMenuW(menu, MF_STRING | (r.options[i].first == *r.number ? MF_CHECKED : 0), i + 1, r.options[i].second);
    POINT at{r.area.right - p.px(10), r.area.bottom - p.px(6)};
    ClientToScreen(p.window, &at);
    int chosen = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_NONOTIFY, at.x, at.y, p.window, nullptr);
    DestroyMenu(menu);
    if (chosen && panel) pick(p, r, r.options[chosen - 1].first);
}

void press(Panel &p, int x, int y) {
    p.showsFocus = false;
    InvalidateRect(p.window, nullptr, FALSE);
    for (size_t i = 0; i < p.rows.size(); i++) {
        Row &r = p.rows[i];
        if (!PtInRect(&r.area, {x, y}) || !r.enabled()) continue;
        p.focus = int(i);
        if (r.kind == Kind::toggle) return flip(p, r);
        if (r.kind == Kind::choice) return openChoices(p, r);
        if (r.kind == Kind::segments) {
            for (size_t k = 0; k < r.options.size(); k++) {
                RECT f = segmentArea(p, r, int(k));
                if (PtInRect(&f, {x, y})) return pick(p, r, r.options[k].first);
            }
            return;
        }
        auto [left, right] = sliderTrack(p, r);
        if (x < left - p.px(12) || x > right + p.px(12)) return;
        p.dragging = int(i);
        SetCapture(p.window);
        slideTo(p, r, r.lo + (r.hi - r.lo) * (x - left) / double(right - left));
        return;
    }
}

void key(Panel &p, WPARAM k) {
    Row &r = p.rows[p.focus];
    if (k == VK_ESCAPE) { DestroyWindow(p.window); return; }
    if (k == VK_TAB) {
        int step = GetKeyState(VK_SHIFT) < 0 ? -1 : 1, count = int(p.rows.size());
        if (p.showsFocus) do p.focus = (p.focus + step + count) % count; while (!p.rows[p.focus].enabled());
        p.showsFocus = true;
        InvalidateRect(p.window, nullptr, FALSE);
        return;
    }
    int step = k == VK_LEFT || k == VK_DOWN ? -1 : k == VK_RIGHT || k == VK_UP ? 1 : 0;
    bool act = k == VK_SPACE || k == VK_RETURN;
    if ((!step && !act) || !r.enabled()) return;
    p.showsFocus = true;
    InvalidateRect(p.window, nullptr, FALSE);
    if (r.kind == Kind::toggle && act) flip(p, r);
    if (r.kind == Kind::choice && act) openChoices(p, r);
    if (r.kind == Kind::slider && step) { slideTo(p, r, *r.amount + step * 0.05); keep(p); }
    if (r.kind == Kind::segments && step) pick(p, r, std::clamp(*r.number + step, r.options.front().first, r.options.back().first));
}

void dressUp(Panel &p) {
    p.dark = prefersDark();
    BOOL dark = p.dark;
    DwmSetWindowAttribute(p.window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    InvalidateRect(p.window, nullptr, FALSE);
}

void setUnit(Panel &p, UINT dpi) {
    p.unit = dpi / 96.0;
    makeFonts(p);
}

SIZE outerSize(Panel &p, UINT dpi) {
    SIZE inner = layout(p);
    RECT r{0, 0, inner.cx, inner.cy};
    AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongPtrW(p.window, GWL_STYLE)), FALSE, 0, dpi);
    return {r.right - r.left, r.bottom - r.top};
}

LRESULT CALLBACK procedure(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (!panel || panel->window != w) return DefWindowProcW(w, m, wp, lp);
    Panel &p = *panel;
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        paint(p, dc);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONDOWN: press(p, GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
    case WM_MOUSEMOVE:
        if (p.dragging >= 0) {
            Row &r = p.rows[p.dragging];
            auto [left, right] = sliderTrack(p, r);
            slideTo(p, r, r.lo + (r.hi - r.lo) * (GET_X_LPARAM(lp) - left) / double(right - left));
        }
        return 0;
    case WM_LBUTTONUP: if (p.dragging >= 0) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: p.dragging = -1; keep(p); return 0;
    case WM_KEYDOWN: key(p, wp); return 0;
    case WM_ACTIVATE:
        p.login = OpenAtLogin::isOn();
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_DPICHANGED: {
        setUnit(p, LOWORD(wp));
        SIZE size = outerSize(p, LOWORD(wp));
        auto *r = reinterpret_cast<RECT *>(lp);
        SetWindowPos(w, nullptr, r->left, r->top, size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    }
    case WM_DESTROY:
        keep(p);
        for (HFONT f : {p.text, p.bold, p.fine}) DeleteObject(f);
        delete panel;
        panel = nullptr;
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

} // namespace

void SettingsWindow::show(Settings &settings, std::function<void()> changed) {
    if (!panel) {
        HINSTANCE app = GetModuleHandleW(nullptr);
        WNDCLASSEXW c{sizeof c};
        c.lpfnWndProc = procedure;
        c.hInstance = app;
        c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
        c.hIcon = LoadIconW(app, MAKEINTRESOURCEW(1));
        c.lpszClassName = L"BooSettings";
        RegisterClassExW(&c);

        POINT mouse{};
        GetCursorPos(&mouse);
        MONITORINFO info{sizeof info};
        GetMonitorInfoW(MonitorFromPoint(mouse, MONITOR_DEFAULTTONEAREST), &info);
        const RECT &a = info.rcWork;
        panel = new Panel;
        panel->s = &settings;
        panel->changed = std::move(changed);
        panel->login = OpenAtLogin::isOn();
        build(*panel);
        panel->window = CreateWindowExW(0, L"BooSettings", L"Boo Settings", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                        (a.left + a.right) / 2, (a.top + a.bottom) / 2, 100, 100, nullptr, nullptr, app, nullptr);
        if (!panel->window) { delete panel; panel = nullptr; return; }
        UINT dpi = GetDpiForWindow(panel->window);
        setUnit(*panel, dpi);
        SIZE size = outerSize(*panel, dpi);
        SetWindowPos(panel->window, nullptr, (a.left + a.right - size.cx) / 2, std::max<LONG>(a.top, (a.top + a.bottom - size.cy) / 2),
                     size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
        dressUp(*panel);
    }
    ShowWindow(panel->window, IsIconic(panel->window) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(panel->window);
}

void SettingsWindow::refresh() { if (panel) dressUp(*panel); }
