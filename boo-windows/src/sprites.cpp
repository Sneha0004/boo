#include "sprites.h"
#include "sprite_data.h"
#include <set>

template <size_t P, size_t R>
static Strip unpack(int sheetWidth, const uint32_t (&palette)[P], const uint16_t (&runs)[R]) {
    Strip s;
    s.sheetWidth = sheetWidth;
    s.frames = sheetWidth / Strip::width;
    s.pixels.reserve(sheetWidth * Strip::height * 2);
    for (size_t i = 0; i < R; i += 2) s.pixels.insert(s.pixels.end(), runs[i], palette[runs[i + 1]]);

    auto same = [&](int a, int b) {
        for (int y = 0; y < Strip::height * 2; y++)
            for (int x = 0; x < Strip::width; x++)
                if (s.body(a, x, y) != s.body(b, x, y)) return false;
        return true;
    };
    for (int f = 0; f < s.frames; f++) {
        int first = 0;
        while (!same(first, f)) first++;
        s.looks.push_back(first);
    }
    return s;
}

namespace Sprites {
const Strip idle = unpack(idle_w, idle_pal, idle_runs);
const Strip nudge = unpack(nudge_w, nudge_pal, nudge_runs);
const Strip twirl = unpack(twirl_w, twirl_pal, twirl_runs);
const Strip sleep = unpack(sleep_w, sleep_pal, sleep_runs);
}

Color emoteColor(Emote e) {
    switch (e) {
    case Emote::heart: return {1.00, 0.42, 0.56, 1};
    case Emote::zed: return {0.72, 0.78, 1.00, 1};
    case Emote::surprise: return {1.00, 0.82, 0.30, 1};
    case Emote::bat: break;
    }
    return {0.45, 0.35, 0.70, 1};
}

const char *const *emotePixels(Emote e, double age) {
    static const char *const heart[] = {".#.#.", "#####", "#####", ".###.", "..#..", nullptr};
    static const char *const zed[] = {"#####", "...#.", "..#..", ".#...", "#####", nullptr};
    static const char *const surprise[] = {"##", "##", "##", "..", "##", nullptr};
    static const char *const batUp[] = {"#.........#", "##..#.#..##", "###.###.###",
                                        ".#########.", "...#####...", ".....#.....", nullptr};
    static const char *const batDown[] = {"...........", "....#.#....", "....###....",
                                          ".#########.", "####.#.####", "##.......##", nullptr};
    switch (e) {
    case Emote::heart: return heart;
    case Emote::zed: return zed;
    case Emote::surprise: return surprise;
    case Emote::bat: break;
    }
    return int(age * 9) % 2 == 0 ? batUp : batDown;
}

namespace Cobweb {

Pixels line(Point a, Point b) {
    int steps = std::max(1, int(std::round(std::max(std::fabs(b.x - a.x), std::fabs(b.y - a.y)))));
    Pixels out;
    for (int i = 0; i <= steps; i++) {
        double t = double(i) / steps;
        out.push_back({int(std::round(a.x + (b.x - a.x) * t)), int(std::round(a.y + (b.y - a.y) * t))});
    }
    return out;
}

/// A quarter of a spider web, as pixels from the corner it hangs in.
static Pixels quarter(double radius) {
    const double pi = 3.14159265358979323846;
    const double spokes[] = {0, 30 * pi / 180, 60 * pi / 180, 90 * pi / 180};
    std::set<std::pair<int, int>> seen;
    auto draw = [&](Point a, Point b) { for (auto p : line(a, b)) seen.insert(p); };
    auto at = [](double angle, double r) { return Point{std::cos(angle) * r, std::sin(angle) * r}; };
    for (double angle : spokes) draw({}, at(angle, radius));
    for (double r : {radius * 0.45, radius * 0.8})
        for (int i = 0; i < 3; i++) {
            Point sag = at((spokes[i] + spokes[i + 1]) / 2, r * 0.84);
            draw(at(spokes[i], r), sag);
            draw(sag, at(spokes[i + 1], r));
        }
    return Pixels(seen.begin(), seen.end());
}

const Pixels large = quarter(20), little = quarter(14);

const char *const spider[] = {"....#....", ".#.###.#.", "#.#####.#", ".#######.", "#.#####.#", "#..###..#", nullptr};
}
