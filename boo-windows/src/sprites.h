// Port of Sprites.swift: the strips, the little emotes and the cobwebs.
#pragma once
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

struct Point { double x = 0, y = 0; };
inline bool operator==(Point a, Point b) { return a.x == b.x && a.y == b.y; }
inline bool operator!=(Point a, Point b) { return !(a == b); }

/// One animation: a strip of 56x64 frames, ghost on the top row, its shadow below.
struct Strip {
    static constexpr int width = 56, height = 64;
    int frames = 0;
    int sheetWidth = 0;
    std::vector<uint32_t> pixels;      // premultiplied BGRA, top row first
    std::vector<int> looks;            // for each frame, the first frame that looks exactly the same

    uint32_t body(int frame, int x, int y) const { return pixels[y * sheetWidth + frame * width + x]; }
    uint32_t shadow(int frame, int x, int y) const { return body(frame, x, y + height); }
};

namespace Sprites {
extern const Strip idle, nudge, twirl, sleep;
}

enum class Emote { heart, zed, surprise, bat };

struct Color { double r, g, b, a; };

Color emoteColor(Emote e);
/// Rows of '#' and '.', top first. Ends with a null pointer.
const char *const *emotePixels(Emote e, double age);

namespace Cobweb {
using Pixels = std::vector<std::pair<int, int>>;
Pixels line(Point a, Point b);
extern const Pixels large, little;
extern const char *const spider[];
}

struct Particle {
    Emote emote;
    double x, y;                       // art pixels, from the canvas' bottom-left
    double age = 0;
    double life = 1.6;
    double driftX = 0, driftY = 9;     // art pixels per second
};
