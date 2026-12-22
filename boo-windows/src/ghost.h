// Port of Ghost.swift: what the ghost is doing, feeling, and where it is.
// Knows nothing about drawing or about Windows. Here y grows UPWARDS, as on the Mac.
#pragma once
#include "sprites.h"
#include <functional>
#include <limits>
#include <optional>
#include <random>
#include <vector>

struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
    double minX() const { return x; }
    double maxX() const { return x + w; }
    double midX() const { return x + w / 2; }
    double minY() const { return y; }
    double maxY() const { return y + h; }
    double midY() const { return y + h / 2; }
    bool contains(Point p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
    Rect inset(double dx, double dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
};

struct Screen { Rect frame, visible; };

/// The drawing area in art pixels: the sprite, plus room for a swishing hem and emotes.
namespace Canvas {
constexpr int width = 112, height = 100, spriteX = 28;
constexpr double anchorX = 56, anchorY = 33;   // the body's centre, from the bottom-left
}

/// Something on screen the ghost can put its hand on.
struct NudgeTarget {
    Point contact;                     // the spot it touches
    double direction = 1;              // +1 pushes right, -1 pushes left
    std::function<bool()> stillThere = [] { return true; };
};

class Ghost {
public:
    enum class Act { idle, nudge, twirl, bliss, dozing, asleep, waking };
    using Found = std::function<void(std::vector<NudgeTarget>)>;
    static constexpr double forever = std::numeric_limits<double>::infinity();

    Ghost(Point position, std::function<std::vector<Screen>()> screens, unsigned seed);

    Point position;                    // centre of the body
    std::optional<Point> home;         // where someone put it down

    // Settings
    double scale = 3;                  // screen pixels per art pixel, always whole
    double unit = 1;                   // screen pixels per 1/96 inch, for distances and speeds
    double weight = 1.25;
    double sideShare = 0.15;
    double sleepAfter = 5 * 60;
    std::optional<std::pair<double, double>> napLengths = std::pair{5 * 60.0, 10 * 60.0};   // none: until woken
    double sleepingOpacity = 0.7;
    bool gathersCobwebs = true;
    bool nudgesAfterWaking = true;

    /// Finds things on screen worth nudging, best first. May answer later.
    std::function<void(Found)> lookAround = [](Found done) { done({}); };

    bool follows() const { return follows_; }
    void setFollows(bool on);
    bool wanders() const { return wanders_; }
    void setWanders(bool on);
    void setScale(double newScale, double newUnit);
    void refreshScreens();
    void shiftVertically(double dy);   // when the main screen's height changes

    // Current picture
    Act act() const { return act_; }
    bool isAsleep() const { return act_ == Act::asleep || act_ == Act::dozing; }
    bool isHeld() const { return isHeld_; }
    Point velocity() const { return velocity_; }
    double lean() const { return lean_; }
    double opacity() const { return opacity_; }
    const std::vector<Particle> &particles() const { return particles_; }
    Rect bodyRect() const;
    std::pair<const Strip *, int> sprite() const;
    double facing() const;
    double sway() const;
    int cobwebs() const;
    int spiderDrop() const;

    // Things you can do to it
    void twirl(int times = 2);
    void sleep(std::optional<double> nap = {});
    void wake();
    void poke();
    void grab(Point mouse);
    void letGo();
    void come(Point point);
    void nudgeSomething();
    /// Bring a message: come out to `spot` and stay there, awake, until `delivered`. Then go back.
    void deliver(Point spot);
    void delivered();
    bool isDelivering() const { return delivering; }
    bool hasArrived() const { return isHeld_ || !destination; }
    void feel(Emote e) { emit(e); }

    void tick(double dt, Point mouse, bool buttonDown);
    /// Seconds until something could look different.
    double nextUpdate() const;

private:
    struct Range { double lo, hi; };

    Act act_ = Act::idle;
    double actTime = 0;
    int twirlsLeft = 0;
    Point velocity_;
    double lean_ = 0, leanVelocity = 0;    // art pixels
    std::vector<Particle> particles_;
    bool isHeld_ = false;
    Point grabOffset;
    bool follows_ = false, wanders_ = true;

    std::optional<Point> destination;
    std::optional<NudgeTarget> target;
    double targetAge = 0;
    int search = 0, retries = 0;
    bool nudgesOnWaking = false;
    std::optional<double> napLength;
    Point lastMouse;
    double mouseRest = 0;
    int nudgeChecks = 0;
    bool delivering = false;
    std::optional<Point> cameFrom;     // where it was before the delivery

    bool chasing = false, strolling = false;
    std::vector<Point> route;
    bool outing = false, crossing = false;
    double nextWhim = 6, sinceTouched = 0, emoteCooldown = 0;

    std::optional<double> strokeAnchor;
    double strokeDirection = 0;
    int strokes = 0;
    double sinceStroke = 0;
    int pokes = 0;
    double sincePoke = 0;
    double opacity_ = 1;

    std::function<std::vector<Screen>()> currentScreens;
    std::vector<Screen> screens;
    double screensAge = 0;
    std::mt19937 rng;

    double random(double lo, double hi);
    int randomInt(int count);
    double friction() const { return 2.4 * weight; }
    double hidden() const { return 24 * scale; }
    bool isStill() const;
    void perform(Act a) { act_ = a; actTime = 0; }
    void touched() { sinceTouched = 0; }
    void settle(Point p);
    void lookForTarget();
    Point standingSpot(const NudgeTarget &t) const;
    bool canStand(const NudgeTarget &t) const;
    NudgeTarget nearestScreenEdge();
    void arrived();
    void forgetPlans();
    void emit(Emote e);
    void releaseBats(int count);
    void advanceAct();
    void feelStrokes(double dt, Point mouse, bool buttonDown);
    void followWhims(double dt);
    void stroll(bool headingBack = false);
    void slipOut(double side);
    std::pair<Range, Range> sideAreas() const;
    bool isAtSide(double x) const;
    void passThroughSides();
    void fleeAcrossScreen();
    void move(double dt, Point mouse);
    Point spotBeside(Point mouse) const;
    void steer(double dt, Point mouse);
    Rect roamArea() const { return roamArea(position); }
    Rect roamArea(Point p) const;
    Point clamp(Point p) const { return clamp(p, roamArea()); }
    static Point clamp(Point p, Rect a);
    void bounceOffEdges(double dt);
};
