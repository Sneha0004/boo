// A line-by-line port of Ghost.swift. Bare distances and speeds are multiplied by `unit`,
// because Windows works in physical pixels where the Mac works in points.
#include "ghost.h"
#include <algorithm>
#include <cmath>

using std::max;
using std::min;

static const int nudgeFrames[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
                                  2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
static const int nudgeFrameCount = sizeof nudgeFrames / sizeof *nudgeFrames;
static const double nudgeFrameTime = 0.2;
/// The fingertip, in art pixels from the body's centre, when facing right.
static const Point hand{13, 6};

Ghost::Ghost(Point p, std::function<std::vector<Screen>()> source, unsigned seed)
    : position(p), currentScreens(std::move(source)), rng(seed) { screens = currentScreens(); }

double Ghost::random(double lo, double hi) {
    return hi > lo ? std::uniform_real_distribution<double>(lo, hi)(rng) : lo;
}
int Ghost::randomInt(int count) { return std::uniform_int_distribution<int>(0, count - 1)(rng); }

void Ghost::setFollows(bool on) {
    follows_ = on;
    forgetPlans();
    home.reset();
    if (on) { wake(); nudgesOnWaking = false; }
}

void Ghost::setWanders(bool on) { wanders_ = on; forgetPlans(); }

void Ghost::setScale(double newScale, double newUnit) {
    if (isHeld_ && scale > 0) {                  // keep the same bit of ghost under the pointer
        grabOffset.x *= newScale / scale;
        grabOffset.y *= newScale / scale;
    }
    scale = newScale;
    unit = newUnit;
}

void Ghost::refreshScreens() { screens = currentScreens(); screensAge = 0; }

void Ghost::shiftVertically(double dy) {
    position.y += dy;
    lastMouse.y += dy;
    if (home) home->y += dy;
    if (cameFrom) cameFrom->y += dy;
    forgetPlans();
}

Rect Ghost::bodyRect() const {
    return {position.x - 13 * scale, position.y - 22 * scale, 26 * scale, 44 * scale};
}

// MARK: Current picture

std::pair<const Strip *, int> Ghost::sprite() const {
    switch (act_) {
    case Act::idle: return {&Sprites::idle, Sprites::idle.looks[int(actTime / 0.2) % Sprites::idle.frames]};
    case Act::nudge: return {&Sprites::nudge, nudgeFrames[min(int(actTime / nudgeFrameTime), nudgeFrameCount - 1)]};
    case Act::twirl: return {&Sprites::twirl, int(actTime / 0.07) % Sprites::twirl.frames};
    case Act::bliss: return {&Sprites::idle, 10};                    // the eyes-closed frame
    case Act::dozing: return {&Sprites::sleep, min(int(actTime / 0.2), 8)};
    case Act::asleep: return {&Sprites::sleep, 7 - int(actTime / 0.9) % 2};
    case Act::waking: break;
    }
    return {&Sprites::sleep, max(8 - int(actTime / 0.07), 0)};
}

double Ghost::facing() const { return act_ == Act::nudge && target ? target->direction : 1; }

double Ghost::sway() const {
    if (act_ == Act::bliss) return int(actTime / 0.16) % 2 == 0 ? -1 : 1;
    if (act_ == Act::nudge) {
        int frame = sprite().second;
        return frame >= 2 && frame <= 12 && frame % 2 == 0 ? facing() : 0;
    }
    return 0;
}

int Ghost::cobwebs() const {
    return !gathersCobwebs || act_ != Act::asleep || actTime < 40 ? 0 : actTime < 120 ? 1 : 2;
}
int Ghost::spiderDrop() const { return 12 + int(std::round(std::sin(actTime * 0.25) * 4)); }

// MARK: Things you can do to it

void Ghost::twirl(int times) {
    forgetPlans();
    nudgesOnWaking = false;
    twirlsLeft = times;
    perform(Act::twirl);
}

void Ghost::sleep(std::optional<double> nap) {
    forgetPlans();
    napLength = nap;
    perform(Act::dozing);
}

void Ghost::wake() {
    touched();
    if (!isAsleep()) return;
    if (cobwebs() > 0) releaseBats(2);
    nudgesOnWaking = nudgesAfterWaking;
    perform(Act::waking);
    emit(Emote::surprise);
}

void Ghost::poke() {
    touched();
    pokes = sincePoke < 0.9 ? pokes + 1 : 1;
    sincePoke = 0;
    if (isAsleep()) return wake();
    forgetPlans();
    if (act_ == Act::nudge) perform(Act::idle);
    if (pokes >= 5) {
        pokes = 0;
        releaseBats(6);
        perform(Act::idle);
        fleeAcrossScreen();
    } else {
        leanVelocity += (randomInt(2) ? 90 : -90) / weight;          // just a flinch
    }
}

void Ghost::grab(Point mouse) {
    wake();
    nudgesOnWaking = false;
    forgetPlans();
    if (act_ == Act::nudge) perform(Act::idle);
    isHeld_ = true;
    cameFrom.reset();                            // someone else decides where it goes now
    velocity_ = {};
    grabOffset = {position.x - mouse.x, position.y - mouse.y};
}

void Ghost::letGo() {
    isHeld_ = false;
    touched();
    double speed = std::hypot(velocity_.x, velocity_.y);
    if (speed > 2600 * unit) {
        velocity_.x *= 2600 * unit / speed;
        velocity_.y *= 2600 * unit / speed;
    }
    velocity_.x /= weight;
    velocity_.y /= weight;
    if (speed > 700 * unit) {
        home.reset();
        twirl(3);
    } else {
        settle({position.x + velocity_.x / friction(), position.y + velocity_.y / friction()});
    }
}

/// Put down at a side, it's free to drift as usual. Anywhere else, that's its spot now.
void Ghost::settle(Point p) {
    Point spot = clamp(p);
    if (isAtSide(spot.x)) home.reset(); else home = spot;
}

void Ghost::come(Point p) {
    wake();
    nudgesOnWaking = false;
    forgetPlans();
    if (act_ == Act::nudge) perform(Act::idle);
    destination = p;
    settle(p);
}

/// Go and put a hand on something that is really there.
void Ghost::nudgeSomething() {
    if (isAsleep()) {
        wake();
        nudgesOnWaking = true;
        return;
    }
    retries = 0;
    lookForTarget();
}

void Ghost::deliver(Point spot) {
    if (isAsleep()) wake(); else emit(Emote::surprise);
    nudgesOnWaking = false;
    touched();
    if (!delivering && !isHeld_) cameFrom = position;
    delivering = true;
    if (isHeld_) return;
    if (act_ == Act::nudge) perform(Act::idle);
    forgetPlans();
    if (!follows_) destination = clamp(spot, roamArea(spot));
}

void Ghost::delivered() {
    delivering = false;
    touched();
    if (cameFrom && !isHeld_ && !follows_ && !isAsleep()) {
        forgetPlans();
        destination = cameFrom;
        strolling = true;
    }
    cameFrom.reset();
}

void Ghost::lookForTarget() {
    forgetPlans();
    if (act_ == Act::nudge) perform(Act::idle);
    int thisSearch = search;
    lookAround([this, thisSearch](std::vector<NudgeTarget> found) {
        if (search != thisSearch || isHeld_ || isAsleep()) return;
        auto it = std::find_if(found.begin(), found.end(), [&](const NudgeTarget &t) { return canStand(t); });
        NudgeTarget choice = it != found.end() ? *it : nearestScreenEdge();
        targetAge = 0;
        destination = standingSpot(choice);
        target = std::move(choice);
    });
}

Point Ghost::standingSpot(const NudgeTarget &t) const {
    return {t.contact.x - t.direction * hand.x * scale, t.contact.y - hand.y * scale};
}

bool Ghost::canStand(const NudgeTarget &t) const {
    Point spot = standingSpot(t), allowed = clamp(spot, roamArea(spot));
    return std::hypot(spot.x - allowed.x, spot.y - allowed.y) < 1;
}

NudgeTarget Ghost::nearestScreenEdge() {
    Rect area = roamArea();
    bool right = position.x > area.midX();
    double y = min(max(position.y + random(-120, 120) * unit, area.minY()), area.maxY());
    NudgeTarget t;
    t.contact = {right ? area.maxX() + 13 * scale : area.minX() - 13 * scale, y + hand.y * scale};
    t.direction = right ? 1 : -1;
    return t;
}

void Ghost::arrived() {
    if (!route.empty()) {
        destination = route.front();
        route.erase(route.begin());
        return;
    }
    destination.reset();
    strolling = false;
    crossing = false;
    if (!target) return;
    velocity_ = {};
    if (target->stillThere()) {
        perform(Act::nudge);
    } else if (retries < 3) {                                        // it moved or closed on the way
        retries++;
        lookForTarget();
    } else {
        target.reset();
    }
}

void Ghost::forgetPlans() {
    destination.reset();
    strolling = false;
    crossing = false;
    route.clear();
    target.reset();
    search++;
}

// MARK: Every frame

void Ghost::tick(double dt, Point mouse, bool buttonDown) {
    actTime += dt;
    sinceTouched += dt;
    sincePoke += dt;
    emoteCooldown -= dt;
    screensAge += dt;
    if (follows_ && mouse != lastMouse) sinceTouched = 0;            // busy following isn't being ignored
    mouseRest = mouse == lastMouse ? mouseRest + dt : 0;
    lastMouse = mouse;

    if (target) {
        targetAge += dt;
        if (act_ != Act::nudge && targetAge > 15) forgetPlans();     // can't get there, never mind
    }
    if (screensAge > 1 && !isStill()) refreshScreens();

    feelStrokes(dt, mouse, buttonDown);
    advanceAct();
    double step = dt * (isAsleep() ? 0.17 : 0.6);                    // drifts off slowly, wakes quickly
    opacity_ = isAsleep() ? max(sleepingOpacity, opacity_ - step) : min(1.0, opacity_ + step);
    followWhims(dt);
    move(min(dt, 0.05), mouse);                                      // a long rest must not become a big jump

    for (auto &p : particles_) {
        p.age += dt;
        p.x += dt * p.driftX;
        p.y += dt * p.driftY;
    }
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(),
                                    [](const Particle &p) { return p.age > p.life; }), particles_.end());
}

// MARK: Resting

bool Ghost::isStill() const {
    return !isHeld_ && !chasing && !destination && velocity_ == Point{} && lean_ == 0 && leanVelocity == 0;
}

double Ghost::nextUpdate() const {
    if (!isStill()) {
        // Coasting to a stop or a last little wobble: too slow for anyone to see the difference.
        bool settling = !isHeld_ && !chasing && !destination && std::hypot(velocity_.x, velocity_.y) < 60 * unit &&
                        std::fabs(lean_) < 1.5 && std::fabs(leanVelocity) < 20;
        return strolling || settling ? 1 / 30.0 : 1 / 60.0;
    }

    double wait = 0.08;
    switch (act_) {
    case Act::idle: {
        const auto &looks = Sprites::idle.looks;
        int count = int(looks.size()), now = int(actTime / 0.2), change = 1;
        while (change < count && looks[(now + change) % count] == looks[now % count]) change++;
        wait = (now + change) * 0.2 - actTime;
        break;
    }
    case Act::asleep: wait = 0.9 - std::fmod(actTime, 0.9); break;
    case Act::twirl: case Act::waking: wait = 0.035; break;
    case Act::nudge: case Act::dozing: case Act::bliss: wait = 0.08; break;
    }
    if (opacity_ != (isAsleep() ? sleepingOpacity : 1)) wait = min(wait, 0.05);
    if (!particles_.empty()) {
        bool bats = std::any_of(particles_.begin(), particles_.end(), [](const Particle &p) { return p.emote == Emote::bat; });
        wait = min(wait, bats ? 1 / 30.0 : 0.1);
    }
    if (follows_ && !isAsleep()) wait = min(wait, mouseRest < 0.5 ? 0.05 : mouseRest < 10 ? 0.12 : 0.25);
    return max(wait, 1 / 60.0);
}

void Ghost::emit(Emote e) { particles_.push_back({e, Canvas::width / 2 + random(-9, 9), 56}); }

void Ghost::releaseBats(int count) {
    for (int i = 0; i < count; i++) {
        double side = i % 2 == 0 ? 1 : -1;
        Particle p{Emote::bat, Canvas::anchorX - 5 + side * (8 + i * 2), 26 + (i / 2) * 12.0};
        p.life = random(1.2, 1.7);
        p.driftX = side * random(12, 26);
        p.driftY = random(8, 22);
        particles_.push_back(p);
    }
}

// The order matters: in the Swift version the first matching case wins.
void Ghost::advanceAct() {
    if (act_ == Act::nudge) {
        int check = int(actTime / 0.3);
        bool lost = check != nudgeChecks && !(target && target->stillThere());
        nudgeChecks = check;
        if (lost || actTime > nudgeFrameTime * nudgeFrameCount) {
            forgetPlans();
            perform(Act::idle);
        }
    } else if (act_ == Act::twirl && actTime > 0.7 * twirlsLeft) {
        perform(Act::idle);
    } else if (act_ == Act::dozing && actTime > 1.8) {
        perform(Act::asleep);
    } else if (act_ == Act::waking && actTime > 0.63) {
        perform(Act::idle);
        if (nudgesOnWaking) nudgeSomething();
        nudgesOnWaking = false;
    } else if (act_ == Act::asleep && actTime > napLength.value_or(forever)) {
        wake();
    } else if (act_ == Act::bliss && sinceStroke > 1.0) {
        perform(Act::idle);
    } else if (act_ == Act::asleep && emoteCooldown <= 0) {
        emit(Emote::zed);
        emoteCooldown = 5;
    }
}

/// Petting: count how often the pointer changes direction while over the ghost.
void Ghost::feelStrokes(double dt, Point mouse, bool buttonDown) {
    sinceStroke += dt;
    if (sinceStroke > 0.8) strokes = 0;
    if (!bodyRect().contains(mouse) || buttonDown || isHeld_) { strokeAnchor.reset(); return; }
    if (!strokeAnchor) { strokeAnchor = mouse.x; strokeDirection = 0; return; }

    double travelled = mouse.x - *strokeAnchor;
    if (travelled * strokeDirection > 0) {
        strokeAnchor = mouse.x;                                      // still going the same way
    } else if (std::fabs(travelled) > 6 * unit) {
        strokeDirection = travelled > 0 ? 1 : -1;
        strokeAnchor = mouse.x;
        strokes++;
        sinceStroke = 0;
    }

    if (strokes < 3) return;
    touched();
    forgetPlans();
    if (act_ == Act::idle || act_ == Act::nudge) perform(Act::bliss);
    if (emoteCooldown <= 0 && sinceStroke < 0.5) {                   // petting a sleeper won't wake it
        emit(Emote::heart);
        emoteCooldown = 0.3;
    }
}

void Ghost::followWhims(double dt) {
    if (act_ != Act::idle || isHeld_ || target || destination || delivering) return;
    bool isInTheWay = !home && !isAtSide(position.x) && wanders_ && !follows_;
    if (sinceTouched > sleepAfter && isInTheWay) return stroll(true);
    if (sinceTouched > sleepAfter) {
        std::optional<double> nap;
        if (napLengths) nap = random(napLengths->first, napLengths->second);
        return sleep(nap);
    }
    if (!wanders_ || follows_) return;
    if (isInTheWay && !outing) nextWhim = min(nextWhim, 3.0);        // after a throw or a nudge, say
    nextWhim -= dt;
    if (nextWhim > 0) return;
    nextWhim = random(15, 35);
    stroll();
}

/// Drift somewhere out of the way: usually within the areas down the sides of the screen,
/// sometimes along the top or bottom, never through the middle. If someone put it down
/// somewhere, it stays around there instead.
void Ghost::stroll(bool headingBack) {
    Rect area = roamArea();
    forgetPlans();
    strolling = true;

    if (home) {
        double dx = random(-110, 110) * unit, dy = random(-60, 60) * unit;
        destination = clamp({home->x + dx, home->y + dy});
        return;
    }

    bool wasOut = !isAtSide(position.x);
    double side = position.x > area.midX() ? 1 : -1;
    outing = !headingBack && randomInt(5) == 0;
    if (outing) {
        // Up or down the side first, then along the edge.
        double band = area.h * 0.08;
        bool top = wasOut ? position.y > area.midY() : randomInt(2) == 1;
        double y = top ? area.maxY() - random(0, band) : area.minY() + random(0, band);
        destination = Point{position.x, y};
        route = {Point{random(area.minX(), area.maxX()), y}};
    } else if (!wasOut && randomInt(4) == 0) {
        slipOut(side);
    } else {
        Range x = side > 0 ? sideAreas().second : sideAreas().first;
        double drift = (wasOut ? 20 : 220) * unit;                   // straight to the side if it's in the way
        double goalX = random(x.lo, x.hi), goalY = position.y + random(-drift, drift);
        destination = clamp({goalX, goalY});
    }
}

/// Leave through a side of the screen and come back in from the other. (Being thrown is
/// different, that still bounces.)
void Ghost::slipOut(double side) {
    Rect area = roamArea();
    double edge = side > 0 ? area.maxX() + 13 * scale : area.minX() - 13 * scale;
    Point beyond{edge + side * 100 * unit, position.y};
    bool hasNeighbour = std::any_of(screens.begin(), screens.end(), [&](const Screen &s) { return s.frame.contains(beyond); });
    Range left = sideAreas().first;
    double depth = 13 * scale + random(0, left.hi - left.lo);
    destination = Point{edge + side * (depth + (hasNeighbour ? 0 : 2 * hidden())), position.y};
    crossing = true;
}

/// Where the body's centre may be so that all of it is within the side areas.
std::pair<Ghost::Range, Ghost::Range> Ghost::sideAreas() const {
    Rect area = roamArea();
    double room = max(0.0, (area.w + 26 * scale) * sideShare - 26 * scale);
    return {{area.minX(), area.minX() + room}, {area.maxX() - room, area.maxX()}};
}

bool Ghost::isAtSide(double x) const {
    auto [left, right] = sideAreas();
    return x < left.hi + 10 * unit || x > right.lo - 10 * unit;
}

/// Once fully out on one side, carry on from the other.
void Ghost::passThroughSides() {
    double left = forever, right = -forever;
    for (auto &s : screens)
        if (s.frame.minY() <= position.y && position.y <= s.frame.maxY()) {
            left = min(left, s.frame.minX());
            right = max(right, s.frame.maxX());
        }
    if (left > right) return;
    double lap = right - left + 2 * hidden();
    double shift = position.x > right + hidden() ? -lap : position.x < left - hidden() ? lap : 0;
    if (shift == 0) return;
    position.x += shift;
    if (destination) {
        Point goal{destination->x + shift, destination->y};
        destination = clamp(goal, roamArea(goal));
    }
}

void Ghost::fleeAcrossScreen() {
    Rect area = roamArea();
    double x = position.x < area.midX() ? area.maxX() - 40 * unit : area.minX() + 40 * unit;
    strolling = false;
    crossing = false;
    destination = clamp({x, random(area.minY(), area.maxY())});
    velocity_.x = (x > position.x ? 500 : -500) * unit;
}

// MARK: Movement

void Ghost::move(double dt, Point mouse) {
    if (isHeld_) {
        Point next{mouse.x + grabOffset.x, mouse.y + grabOffset.y};
        double blend = min(1.0, dt * 14);                            // smoothed, so a throw feels right
        velocity_.x += ((next.x - position.x) / dt - velocity_.x) * blend;
        velocity_.y += ((next.y - position.y) / dt - velocity_.y) * blend;
        position = next;
    } else {
        steer(dt, mouse);
        position.x += velocity_.x * dt;
        position.y += velocity_.y * dt;
        if (crossing) passThroughSides();
        else if (!chasing && !target) bounceOffEdges(dt);
    }

    // The hem trails behind on a loose spring.
    double goal = max(-8.0, min(8.0, -velocity_.x / (70 * unit)));
    leanVelocity += ((goal - lean_) * 160 - leanVelocity * 9) * dt;
    lean_ = max(-9.0, min(9.0, lean_ + leanVelocity * dt));
    if (velocity_ == Point{} && std::fabs(lean_) < 0.3 && std::fabs(leanVelocity) < 4) { lean_ = 0; leanVelocity = 0; }
}

/// Just below and to the right of the pointer, or the other side where there's no room.
Point Ghost::spotBeside(Point mouse) const {
    Rect area = roamArea(mouse);
    double dx = 13 * scale + 8 * unit, dy = 22 * scale + 6 * unit;
    return clamp({mouse.x + dx <= area.maxX() ? mouse.x + dx : mouse.x - dx,
                  mouse.y - dy >= area.minY() ? mouse.y - dy : mouse.y + dy}, area);
}

void Ghost::steer(double dt, Point mouse) {
    std::optional<Point> goal = destination;
    double topSpeed = (strolling ? 110 : 420) * unit;

    if (follows_ && !target && !isAsleep() && act_ != Act::bliss) {
        // Keep up when the pointer gets away, and settle into place once it rests.
        // In between it holds still, so you can reach over and pet it.
        Point spot = spotBeside(mouse);
        double off = std::hypot(spot.x - position.x, spot.y - position.y);
        double reach = std::hypot(spot.x - mouse.x, spot.y - mouse.y) + 25 * unit;
        bool over = bodyRect().contains(mouse);
        if (off > reach || (off > 10 * unit && mouseRest > 0.4 && !over)) chasing = true;
        if (off < 3 * unit || (off < reach && over)) chasing = false;
        if (chasing) goal = spot; else goal.reset();
        topSpeed = 1600 * unit;
    } else {
        chasing = false;
    }

    if (!goal || isAsleep() || act_ == Act::nudge) {
        double drag = std::exp(-dt * (follows_ && act_ != Act::twirl ? 8 : friction()));
        velocity_.x *= drag;
        velocity_.y *= drag;
        if (std::hypot(velocity_.x, velocity_.y) < 8 * unit) velocity_ = {};
        return;
    }

    double dx = goal->x - position.x, dy = goal->y - position.y;
    double distance = std::hypot(dx, dy);
    if (destination && distance < (target ? 1.5 : 6) * unit) {
        if (target) position = *goal;                                // the hand has to land exactly
        return arrived();
    }
    double speed = min(topSpeed, max(distance * (chasing ? 4 : 1.3), (target ? 35 : strolling ? 30 : 0) * unit));
    double grip = min(1.0, dt * (chasing ? 12 : 5));
    velocity_.x += (dx / max(distance, 1.0) * speed - velocity_.x) * grip;
    velocity_.y += (dy / max(distance, 1.0) * speed - velocity_.y) * grip;
}

/// Where the body's centre may go on the screen containing (or closest to) a point.
Rect Ghost::roamArea(Point p) const {
    Rect visible{0, 0, 1200, 800};
    double best = forever;
    for (auto &s : screens) {
        const Rect &r = s.frame;
        double d = std::hypot(max({r.minX() - p.x, 0.0, p.x - r.maxX()}), max({r.minY() - p.y, 0.0, p.y - r.maxY()}));
        if (d < best) { best = d; visible = s.visible; }
    }
    return visible.inset(13 * scale, 26 * scale);
}

Point Ghost::clamp(Point p, Rect a) {
    return {min(max(p.x, a.minX()), a.maxX()), min(max(p.y, a.minY()), a.maxY())};
}

/// Turns back at the edge and eases inside, so being dropped half off screen isn't a jump.
void Ghost::bounceOffEdges(double dt) {
    Point safe = clamp(position);
    double dx = safe.x - position.x, dy = safe.y - position.y;
    if (dx * velocity_.x < 0) velocity_.x *= -min(0.8, 0.6 / weight);
    if (dy * velocity_.y < 0) velocity_.y *= -min(0.8, 0.6 / weight);
    double ease = min(1.0, dt * 12);
    position.x += dx * ease;
    position.y += dy * ease;
}
