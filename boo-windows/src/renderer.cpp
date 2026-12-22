#include "renderer.h"
#include <cstring>

bool Renderer::refresh(const Ghost &g, Area &changed) {
    int webs = g.cobwebs();
    picture.assign({g.sprite().second, int(std::round(g.lean())), int(g.sway()), g.isHeld(), int(g.act()),
                    int(g.facing()), webs, webs == 2 ? g.spiderDrop() : 0});
    for (auto &p : g.particles()) {
        picture.push_back(int(p.x));
        picture.push_back(int(p.y));
        picture.push_back(int(p.age * 10));
    }
    if (picture == lastPicture) return false;
    std::swap(picture, lastPicture);
    std::memcpy(before, pixels, sizeof pixels);
    render(g);

    changed = {Canvas::width, Canvas::height, 0, 0};
    for (int y = 0; y < Canvas::height; y++) {
        const uint32_t *a = before + y * Canvas::width, *b = pixels + y * Canvas::width;
        if (!std::memcmp(a, b, Canvas::width * sizeof *a)) continue;
        int left = 0, right = Canvas::width;
        while (a[left] == b[left]) left++;
        while (a[right - 1] == b[right - 1]) right--;
        changed = {std::min(changed.left, left), std::min(changed.top, y), std::max(changed.right, right), y + 1};
    }
    return changed.bottom > 0;
}

void Renderer::render(const Ghost &g) {
    std::memset(pixels, 0, sizeof pixels);
    drawBody(g);
    drawCobwebs(g);
    for (auto &p : g.particles()) drawParticle(p);
}

void Renderer::over(int x, int row, uint32_t s) {
    if (x < 0 || x >= Canvas::width || row < 0 || row >= Canvas::height || !(s >> 24)) return;
    uint32_t &d = pixels[row * Canvas::width + x];
    uint32_t rest = 255 - (s >> 24), out = 0;
    for (int shift = 0; shift < 32; shift += 8)
        out |= (((s >> shift) & 255) + (((d >> shift) & 255) * rest + 127) / 255) << shift;
    d = out;
}

void Renderer::fill(int x, int y, Color c) {
    auto byte = [](double v) { return uint32_t(std::round(v * 255)); };
    over(x, Canvas::height - 1 - y, byte(c.a) << 24 | byte(c.r * c.a) << 16 | byte(c.g * c.a) << 8 | byte(c.b * c.a));
}

void Renderer::drawBody(const Ghost &g) {
    auto [strip, frame] = g.sprite();
    const int top = Canvas::height - Strip::height;
    if (!g.isHeld())
        for (int y = 0; y < Strip::height; y++)
            for (int x = 0; x < Strip::width; x++) over(Canvas::spriteX + x, top + y, strip->shadow(frame, x, y));

    // Rows of pixels slide sideways, more towards the hem.
    bool leans = int(std::round(g.lean())) != 0;
    int left = Canvas::spriteX + int(g.sway() * g.facing());
    for (int y = 0; y < Strip::height; y++) {
        double down = std::max(0.0, (y - 14) / 40.0);
        int shift = leans ? int(std::round(g.lean() * g.facing() * down * down)) : 0;
        for (int x = 0; x < Strip::width; x++) {
            int at = left + shift + x;
            over(g.facing() < 0 ? Canvas::width - 1 - at : at, top + y, strip->body(frame, x, y));
        }
    }
}

/// Webs between the sleeping ghost and the floor. Later also a strand from the top of its
/// head, over a high point on the right and down to the floor, with a spider hanging off it.
void Renderer::drawCobwebs(const Ghost &g) {
    int webs = g.cobwebs();
    if (!webs) return;
    const int S = Canvas::spriteX, floor = 6, left = S + 17, right = S + 38;
    Point head{S + 30.0, 48}, hook{S + 55.0, 55}, ground{S + 69.0, double(floor)};
    const int knot = 52, spiderX = S + 45, spiderY = knot - g.spiderDrop();
    for (int offset : {-1, 0}) {
        Color c = offset ? Color{0, 0, 0, 0.3} : Color{0.97, 0.97, 0.97, 0.9};
        for (auto [x, y] : Cobweb::large) fill(right + x, floor + y + offset, c);
        if (webs < 2) continue;
        for (auto [x, y] : Cobweb::little) fill(left - x, floor + y + offset, c);
        for (auto [x, y] : Cobweb::line(head, hook)) fill(x, y + offset, c);
        for (auto [x, y] : Cobweb::line(hook, ground)) fill(x, y + offset, c);
        for (int y = spiderY; y < knot; y++) fill(spiderX - offset, y, c);
    }
    if (webs < 2) return;
    // Not quite black, so it still shows on dark wallpapers.
    for (int r = 0; Cobweb::spider[r]; r++)
        for (int c = 0; Cobweb::spider[r][c]; c++)
            if (Cobweb::spider[r][c] == '#') fill(spiderX - 4 + c, spiderY - r, {0.33, 0.26, 0.48, 1});
}

void Renderer::drawParticle(const Particle &p) {
    double fade = std::max(0.0, std::min(1.0, (p.life - p.age) / 0.4));
    int wobble = p.emote == Emote::bat ? 0 : int(std::round(std::sin(p.age * 4) * 1.5));
    auto rows = emotePixels(p.emote, p.age);
    int count = 0;
    while (rows[count]) count++;
    auto draw = [&](Color color, int dx, int dy) {
        color.a *= fade;
        for (int r = 0; r < count; r++)
            for (int c = 0; rows[r][c]; c++)
                if (rows[r][c] == '#')
                    fill(int(std::round(p.x)) + wobble + c + dx, int(std::round(p.y)) + count - r + dy, color);
    };
    // A dark edge keeps emotes readable on any wallpaper.
    const Color ink{0.16, 0.13, 0.24, 1};
    draw(ink, -1, 0); draw(ink, 1, 0); draw(ink, 0, -1); draw(ink, 0, 1);
    draw(emoteColor(p.emote), 0, 0);
}
