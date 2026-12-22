// Replays reference/how-these-were-made/main.swift. Run test/check.py to compare with the Mac's results.
#include "../src/renderer.h"
#include <cstdio>
#include <string>
using std::string;
static const Rect vis{1512, -323, 3440, 1415}, frameRect{1512, -323, 3440, 1440};
static const Point away{-9999, -9999}, mid{vis.midX(), vis.midY()};
static const double dt = 1 / 60.0;
static string out;
static Ghost make(double unit = 1) {
    Ghost g(mid, [] { return std::vector<Screen>{{frameRect, vis}}; }, 7);
    g.setWanders(false); g.sleepAfter = Ghost::forever; g.setScale(3 * unit, unit);
    return g;
}
static void run(Ghost &g, double s) { for (int i = 0; i < int(std::round(s / dt)); i++) g.tick(dt, away, false); }
static void shot(Ghost &g, const char *n) {
    static Renderer r; r.render(g);
    FILE *f = fopen((out + "/" + n + ".raw").c_str(), "wb"); fwrite(r.pixels, 1, sizeof r.pixels, f); fclose(f);
}
template <class S, class E> static void trace(const char *n, int steps, S setup, E each) {
    Ghost g = make(); setup(g);
    FILE *f = fopen((out + "/" + n + ".csv").c_str(), "w");
    const char *names[] = {"idle","nudge","twirl","bliss","dozing","asleep","waking"};
    for (int i = 0; i < steps; i++) {
        auto [m, b] = each(g, i); g.tick(dt, m, b);
        fprintf(f, "%d,%.4f,%.4f,%.4f,%.4f,%.4f,%s\n", i, g.position.x, g.position.y, g.velocity().x, g.velocity().y, g.lean(), names[int(g.act())]);
    }
    fclose(f);
}
static int failures = 0;
#define CHECK(c) do { if (!(c)) { failures++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)
int main(int, char **argv) {
    out = argv[1];
    using P = std::pair<Point, bool>;
    { auto g = make(); run(g, .05); shot(g, "01-idle"); }
    for (double d : {1.0, -1.0}) {
        auto g = make();
        g.lookAround = [d](Ghost::Found done) { NudgeTarget t; t.contact = {mid.x + 100 * d, mid.y}; t.direction = d; done({t}); };
        g.nudgeSomething(); while (g.act() != Ghost::Act::nudge) run(g, dt);
        CHECK(std::fabs(g.position.x + d * 39 - (mid.x + 100 * d)) < 1e-6);
        run(g, .9); shot(g, d > 0 ? "02-nudge-right" : "03-nudge-left");
    }
    { auto g = make(); g.twirl(); run(g, .25); shot(g, "04-twirl"); }
    { auto g = make(); g.grab(mid); Point m = mid; for (int i = 0; i < 20; i++) { m.x += 6; g.tick(dt, m, true); } shot(g, "05-held-dragged-right"); }
    { auto g = make(); g.gathersCobwebs = false; g.sleep(); run(g, 4); shot(g, "06-asleep"); }
    { auto g = make(); g.sleep(); run(g, 60); while (!g.particles().empty()) run(g, dt); shot(g, "07-asleep-one-web"); }
    { auto g = make(); g.sleep(); run(g, 150); while (!g.particles().empty()) run(g, dt); shot(g, "08-asleep-two-webs-spider"); }
    { auto g = make(); g.sleep(); run(g, 2); while (g.particles().empty() || g.particles()[0].age < .5) run(g, dt); shot(g, "look-zed"); }
    { auto g = make(); g.sleep(); run(g, 3); g.wake(); run(g, .3); shot(g, "look-surprise"); }
    { auto g = make(); for (int i = 0; i < 80; i++) g.tick(dt, {mid.x + (i / 6 % 2 == 0 ? -10 : 10), mid.y}, false); shot(g, "look-petted-hearts"); CHECK(g.act() == Ghost::Act::bliss); }
    { auto g = make(); for (int i = 0; i < 5; i++) { g.poke(); run(g, .1); } run(g, .4); shot(g, "look-poked-bats"); }
    trace("trace-come-here", 240, [](Ghost &g) { g.come({mid.x - 300, mid.y + 150}); }, [](Ghost &, int) { return P{away, false}; });
    Point t0{vis.maxX() - 800, mid.y};
    trace("trace-throw", 300, [&](Ghost &g) { g.position = t0; g.grab(t0); }, [&](Ghost &g, int i) {
        if (i == 15) g.letGo(); double k = std::min(i, 15); return P{{t0.x + 30 * k, t0.y + 12 * k}, i < 15}; });
    trace("trace-follow", 360, [](Ghost &g) { g.setFollows(true); }, [](Ghost &, int i) {
        double k = i < 60 ? 0 : std::min(i - 60, 100); return P{{mid.x + 4 * k, mid.y - 2 * k}, false}; });

    // A day in the life, at several display scalings: always comes back on screen, always moves on.
    for (double unit : {1.0, 1.25, 1.5, 2.0}) {
        auto g = make(unit); g.setScale(std::round(3 * unit), unit); g.setWanders(true); g.sleepAfter = 300;
        double outside = 0, worst = 0; int naps = 0, nudges = 0, wakeups = 0; auto before = g.act();
        double t = 0;
        while (t < 8 * 3600) {
            double w = g.nextUpdate(); CHECK(w >= 1 / 60.0 - 1e-9 && w < 4); t += w; wakeups++;
            g.tick(w, away, false);
            CHECK(std::isfinite(g.position.x) && std::isfinite(g.position.y));
            outside = vis.contains(g.position) ? 0 : outside + w; worst = std::max(worst, outside);
            if (g.act() != before) { naps += g.act() == Ghost::Act::asleep; nudges += g.act() == Ghost::Act::nudge; before = g.act(); }
        }
        printf("scaling %.0f%%: 8 h, %d naps, %d nudges, %.1f wakeups/s, longest off screen %.1f s\n", unit * 100, naps, nudges, wakeups / t, worst);
        CHECK(naps > 10); CHECK(nudges > 10); CHECK(worst < 30);
    }
    printf("%s\n", failures ? "PROBLEMS" : "behaviour ok");
    return failures != 0;
}
