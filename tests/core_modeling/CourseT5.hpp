#pragma once
// CM5.e.1: the actual T5 Tutorial 1 profile (training T5 "Add Part Features", pages 4-15,
// Figures 5-2, 5-13 and 5-15), with an analytical oracle that does not use the kernel.
//
// Dimensions from the course: R69 slot centre arc over 60 degrees, slot width 26 (R13
// ends), 2x diameter 15 holes at the slot ends, R19 hub with a diameter 13 hole at the
// origin, bar 20 wide, 4x R5 fillets (inclined line to bar, bar to slot inner arc), left
// block 50 high with a 30 wide notch of 28 degrees, horizontal dimensions 49, 61 and 90 from
// the origin to the virtual sharp, the notch apex and the left edge, and 75 degrees between
// the upper-left horizontal line and the inclined line. Front Plane, millimetres.
//
// Also the T5 Tutorial 2 revolve section (pages 32-37, Figures 5-40 to 5-44) and the T5
// Tutorial 3 outer loop (pages 38-41, Figures 5-47 and 5-48), for the 3 mm inward thin
// extrusion.
#include "sketch/Sketch.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <vector>
namespace course_t5 {
using cad::sketch::Vec2;
constexpr double pi = std::numbers::pi, mm = 1e-3;
inline double rad(double degrees) {
    return degrees * pi / 180;
}
// One boundary element in traversal order: the outer loop counterclockwise, holes
// clockwise, so the material is always on the left.
struct Element {
    bool arc = false;
    Vec2 a, b;        // line ends (mm)
    Vec2 c;           // arc centre (mm)
    double r = 0;     // arc radius (mm)
    double t0 = 0;    // arc start angle (rad)
    double sweep = 0; // signed: > 0 counterclockwise about c
    Vec2 start() const {
        return arc ? Vec2{c.x + r * std::cos(t0), c.y + r * std::sin(t0)} : a;
    }
    Vec2 end() const {
        return arc ? Vec2{c.x + r * std::cos(t0 + sweep), c.y + r * std::sin(t0 + sweep)} : b;
    }
};
using Loop = std::vector<Element>;
inline Element line(Vec2 a, Vec2 b) {
    return {false, a, b, {}, 0, 0, 0};
}
inline Element arc(Vec2 c, double r, double t0, double sweep) {
    return {true, {}, {}, c, r, t0, sweep};
}
struct Profile {
    Loop outer;
    std::vector<Loop> holes;
};
// The upper half from (82, 0) to the notch apex, counterclockwise; the lower half is its
// mirror image traversed back.
inline Profile tutorial1() {
    const double hubX = std::sqrt(19. * 19 - 10 * 10);              // bar meets R19
    const double notchY = 15 - 29 * std::tan(rad(14));              // 28 deg notch apex
    const double shoulderX = -49 - 15 / std::tan(rad(75));          // 75 deg line top
    const Vec2 cap{69 * std::cos(rad(30)), 69 * std::sin(rad(30))}; // slot end centre
    const Vec2 slotFillet{std::sqrt(51. * 51 - 15 * 15), 15};       // R5 inside R56
    const double slotTangent = std::atan2(slotFillet.y, slotFillet.x);
    const double tangentLength = 5 * std::tan(rad(75) / 2); // R5 on 75 deg turn
    const Vec2 barFillet{-49 + tangentLength, 15};
    std::vector<Element> upper{
        arc({0, 0}, 82, 0, rad(30)),
        arc(cap, 13, rad(30), pi),
        arc({0, 0}, 56, rad(30), slotTangent - rad(30)),
        arc(slotFillet, 5, slotTangent, -pi / 2 - slotTangent),
        line({slotFillet.x, 10}, {hubX, 10}),
        arc({0, 0}, 19, std::asin(10. / 19), pi - 2 * std::asin(10. / 19)),
        line({-hubX, 10}, {barFillet.x, 10}),
        arc(barFillet, 5, -pi / 2, -rad(75)),
        line({barFillet.x + 5 * std::cos(rad(-165)), 15 + 5 * std::sin(rad(-165))},
             {shoulderX, 25}),
        line({shoulderX, 25}, {-90, 25}),
        line({-90, 25}, {-90, 15}),
        line({-90, 15}, {-61, notchY}),
    };
    Profile p;
    p.outer = upper;
    p.outer.push_back(line({-61, notchY}, {-61, -notchY}));
    for (auto it = upper.rbegin(); it != upper.rend(); ++it) {
        auto e = *it;
        if (e.arc) {
            // Mirror about the x axis and traverse back: same signed sweep.
            e.c.y = -e.c.y;
            e.t0 = -(e.t0 + e.sweep);
        } else
            e = line({e.b.x, -e.b.y}, {e.a.x, -e.a.y});
        p.outer.push_back(e);
    }
    for (auto [centre, radius] :
         {std::pair{Vec2{0, 0}, 6.5}, std::pair{cap, 7.5}, std::pair{Vec2{cap.x, -cap.y}, 7.5}})
        p.holes.push_back({arc(centre, radius, 0, -2 * pi)});
    return p;
}
// T5 Tutorial 2: a stepped section of uniform 5 thickness above the horizontal centreline
// (the x axis). Diameters 30, 60, 80, 160 and 170; horizontal ordinates 35, 40, 45 and 165
// from the upper right vertical line, the origin at 45; equal treads and equal risers.
// The course reports area 3100.00 mm^2 and centroid (-54.84, 35.65) for this sketch.
inline Profile tutorial2() {
    const std::vector<Vec2> corners{{-120, 15}, {0, 15},   {0, 30},   {-70, 30}, {-70, 50},
                                    {-30, 50},  {-30, 65}, {10, 65},  {10, 80},  {45, 80},
                                    {45, 85},   {5, 85},   {5, 70},   {-35, 70}, {-35, 55},
                                    {-75, 55},  {-75, 40}, {-120, 40}};
    Profile p;
    for (size_t i = 0; i < corners.size(); ++i)
        p.outer.push_back(line(corners[i], corners[(i + 1) % corners.size()]));
    return p;
}
// T5 Tutorial 3: two R18 hooks with R9 bores, centres 60 apart on the x axis, each opened
// by an 8 wide slot at the top. A line tangent to both hooks closes the bottom; a line 15
// above it joins them through 2x R6 fillets. One closed loop, counterclockwise.
// `centres` is the 60 between the hook centres; CM5.e.3 edits it.
inline Profile tutorial3(double centres = 60) {
    const double half = centres / 2;
    const double top = std::sqrt(18. * 18 - 4 * 4), bore = std::sqrt(9. * 9 - 4 * 4);
    const double filletX = half - std::sqrt(24. * 24 - 3 * 3); // R6 centre, 3 above the axis
    const Vec2 right{half, 0}, left{-half, 0};
    const double lip = std::atan2(top, 4), mouth = std::atan2(bore, 4);
    // Each R6 fillet touches its hook on the line of centres, at this angle from the axis.
    const double touch = std::atan2(3, half - filletX);
    Profile p;
    p.outer = {
        line({-half, -18}, {half, -18}),
        arc(right, 18, -pi / 2, lip + pi / 2),
        line({half + 4, top}, {half + 4, bore}),
        arc(right, 9, mouth, -(2 * pi - (pi - 2 * mouth))),
        line({half - 4, bore}, {half - 4, top}),
        arc(right, 18, pi - lip, lip - touch),
        arc({filletX, 3}, 6, -touch, touch - pi / 2),
        line({filletX, -3}, {-filletX, -3}),
        arc({-filletX, 3}, 6, -pi / 2, touch - pi / 2),
        arc(left, 18, touch, lip - touch),
        line({4 - half, top}, {4 - half, bore}),
        arc(left, 9, mouth, -(2 * pi - (pi - 2 * mouth))),
        line({-half - 4, bore}, {-half - 4, top}),
        arc(left, 18, pi - lip, lip + pi / 2),
    };
    return p;
}
// Green's theorem over the elements (mm^2); holes are clockwise, so they subtract.
inline double area(const Loop &loop) {
    double sum = 0;
    for (auto &e : loop)
        if (e.arc)
            sum +=
                e.r * e.r * e.sweep + e.r * (e.c.x * (std::sin(e.t0 + e.sweep) - std::sin(e.t0)) -
                                             e.c.y * (std::cos(e.t0 + e.sweep) - std::cos(e.t0)));
        else
            sum += e.a.x * e.b.y - e.b.x * e.a.y;
    return sum / 2;
}
inline double area(const Profile &p) {
    double total = area(p.outer);
    for (auto &h : p.holes)
        total += area(h);
    return total;
}
// The profile moved a distance d into the material (d < 0: away from it), as a draft moves
// each side face at height h by d = h tan(angle). Lines shift along their normal; arcs keep
// their centre. Neighbours are trimmed or extended to meet again, as drafted faces do. Only
// valid while no element vanishes and no loops touch; `valid` reports that.
struct Offset {
    Profile profile;
    bool valid = true;
};
inline Offset offset(const Profile &p, double d) {
    auto shifted = [d](Element e) {
        if (e.arc) {
            e.r += e.sweep > 0 ? -d : d;
        } else {
            double dx = e.b.x - e.a.x, dy = e.b.y - e.a.y, n = std::hypot(dx, dy);
            Vec2 left{-dy / n * d, dx / n * d};
            e.a = {e.a.x + left.x, e.a.y + left.y};
            e.b = {e.b.x + left.x, e.b.y + left.y};
        }
        return e;
    };
    auto direction = [](const Element &e, bool atEnd) {
        if (!e.arc) {
            double dx = e.b.x - e.a.x, dy = e.b.y - e.a.y, n = std::hypot(dx, dy);
            return Vec2{dx / n, dy / n};
        }
        double t = atEnd ? e.t0 + e.sweep : e.t0, s = e.sweep > 0 ? 1 : -1;
        return Vec2{-std::sin(t) * s, std::cos(t) * s};
    };
    // Intersection of the moved neighbours nearest to where they met before.
    auto meet = [](const Element &x, const Element &y, Vec2 near) {
        auto lineOf = [](const Element &e) {
            double dx = e.b.x - e.a.x, dy = e.b.y - e.a.y;
            return std::pair{e.a, Vec2{dx, dy}};
        };
        if (!x.arc && !y.arc) {
            auto [p, u] = lineOf(x);
            auto [q, v] = lineOf(y);
            double t = ((q.x - p.x) * v.y - (q.y - p.y) * v.x) / (u.x * v.y - u.y * v.x);
            return Vec2{p.x + u.x * t, p.y + u.y * t};
        }
        if (x.arc && y.arc) // only tangent arc-arc junctions occur in this profile
            return near;
        const Element &l = x.arc ? y : x, &c = x.arc ? x : y;
        auto [p, u] = lineOf(l);
        double fx = p.x - c.c.x, fy = p.y - c.c.y, aa = u.x * u.x + u.y * u.y,
               bb = 2 * (fx * u.x + fy * u.y), cc = fx * fx + fy * fy - c.r * c.r;
        double disc = std::max(0., bb * bb - 4 * aa * cc), best = 1e300;
        Vec2 result = near;
        for (double sign : {-1., 1.}) {
            double t = (-bb + sign * std::sqrt(disc)) / (2 * aa);
            Vec2 q{p.x + u.x * t, p.y + u.y * t};
            double dist = std::hypot(q.x - near.x, q.y - near.y);
            if (dist < best) {
                best = dist;
                result = q;
            }
        }
        return result;
    };
    Offset out;
    auto loopOffset = [&](const Loop &loop) {
        Loop moved;
        for (auto &e : loop)
            moved.push_back(shifted(e));
        if (loop.size() == 1) {
            out.valid = out.valid && moved[0].r > 0;
            return moved;
        }
        auto n = loop.size();
        std::vector<Vec2> junction(n);
        for (size_t i = 0; i < n; ++i) {
            auto &x = loop[i], &y = loop[(i + 1) % n];
            auto at = x.end(), u = direction(x, true), v = direction(y, false);
            if (std::abs(u.x * v.y - u.y * v.x) < 1e-9 && u.x * v.x + u.y * v.y > 0)
                // Tangent neighbours stay tangent: the junction moves along the normal.
                junction[i] = {at.x - u.y * d, at.y + u.x * d};
            else
                junction[i] = meet(moved[i], moved[(i + 1) % n], at);
        }
        for (size_t i = 0; i < n; ++i) {
            auto &e = moved[i];
            Vec2 from = junction[(i + n - 1) % n], to = junction[i];
            if (e.arc) {
                double a0 = std::atan2(from.y - e.c.y, from.x - e.c.x),
                       a1 = std::atan2(to.y - e.c.y, to.x - e.c.x);
                double s = std::remainder(a1 - a0 - e.sweep, 2 * pi) + e.sweep;
                out.valid = out.valid && e.r > 0 && s * loop[i].sweep > 0 &&
                            std::abs(s - loop[i].sweep) < pi;
                e.t0 = a0;
                e.sweep = s;
            } else {
                double before =
                    (e.b.x - e.a.x) * (to.x - from.x) + (e.b.y - e.a.y) * (to.y - from.y);
                out.valid = out.valid && before > 0;
                e.a = from;
                e.b = to;
            }
        }
        return moved;
    };
    out.profile.outer = loopOffset(p.outer);
    for (auto &h : p.holes)
        out.profile.holes.push_back(loopOffset(h));
    // Holes must stay clear of the outer boundary: sample its elements.
    for (auto &h : out.profile.holes) {
        auto &circle = h[0];
        for (auto &e : out.profile.outer)
            for (int k = 0; k <= 64; ++k) {
                double t = k / 64.;
                Vec2 q = e.arc ? Vec2{e.c.x + e.r * std::cos(e.t0 + e.sweep * t),
                                      e.c.y + e.r * std::sin(e.t0 + e.sweep * t)}
                               : Vec2{e.a.x + (e.b.x - e.a.x) * t, e.a.y + (e.b.y - e.a.y) * t};
                out.valid = out.valid && std::hypot(q.x - circle.c.x, q.y - circle.c.y) > circle.r;
            }
    }
    return out;
}
// Volume (mm^3) of one drafted direction of depth h (mm): the integral of the offset area,
// by composite Simpson's rule. Requires every section to be valid.
inline double draftedVolume(const Profile &p, double depth, double angle, bool outward,
                            bool *valid = nullptr) {
    const int steps = 400;
    double sum = 0;
    bool ok = true;
    for (int i = 0; i <= steps; ++i) {
        double h = depth * i / steps, d = h * std::tan(angle) * (outward ? -1 : 1);
        auto o = offset(p, d);
        ok = ok && o.valid;
        sum += (i == 0 || i == steps ? 1 : i % 2 ? 4 : 2) * area(o.profile);
    }
    if (valid)
        *valid = ok;
    return sum * depth / steps / 3;
}
// --- Sections that change shape -------------------------------------------------------
// Scope: the drafted Tutorial 1 sections, where it agrees with the engine to 12 digits. It
// is not a general inward offset. On the Tutorial 3 outline moved in 5 (the hook rings fold
// over) it keeps a counterclockwise loop that is not material and over-counts by about
// 3 mm^2; course_mutations.cpp uses a closed form there instead (CM5.e.3).
// Past the first event the drafted faces keep moving and keep their sharp edges (a mitred
// offset): an element of the outer loop that vanishes is dropped and its neighbours meet
// directly, and a hole that reaches the outer boundary opens it. A circular hole moved by d
// is the disk of radius r + d, so the section is the outer loop's own offset minus the
// hole disks. Everything here is plane geometry; the kernel is not used.
inline double green(const Element &e) {
    if (e.arc)
        return (e.r * e.r * e.sweep + e.r * (e.c.x * (std::sin(e.t0 + e.sweep) - std::sin(e.t0)) -
                                             e.c.y * (std::cos(e.t0 + e.sweep) - std::cos(e.t0)))) /
               2;
    return (e.a.x * e.b.y - e.b.x * e.a.y) / 2;
}
// Fraction (0..1) along an arc of the angle t, or -1 when t is not on the arc.
inline double along(const Element &e, double t) {
    double u = std::fmod(e.sweep > 0 ? t - e.t0 : e.t0 - t, 2 * pi);
    if (u < 0)
        u += 2 * pi;
    if (u > std::abs(e.sweep) + 1e-12)
        return u > 2 * pi - 1e-12 ? 0 : -1;
    return std::min(1., u / std::abs(e.sweep));
}
inline Vec2 at(const Element &e, double f) {
    if (e.arc)
        return {e.c.x + e.r * std::cos(e.t0 + e.sweep * f),
                e.c.y + e.r * std::sin(e.t0 + e.sweep * f)};
    return {e.a.x + (e.b.x - e.a.x) * f, e.a.y + (e.b.y - e.a.y) * f};
}
inline Element piece(const Element &e, double f0, double f1) {
    if (e.arc)
        return arc(e.c, e.r, e.t0 + e.sweep * f0, e.sweep * (f1 - f0));
    return line(at(e, f0), at(e, f1));
}
// Fractions along e where it crosses the circle (c, r).
inline std::vector<double> crossings(const Element &e, Vec2 c, double r) {
    std::vector<double> result;
    if (!e.arc) {
        double ux = e.b.x - e.a.x, uy = e.b.y - e.a.y, fx = e.a.x - c.x, fy = e.a.y - c.y;
        double a = ux * ux + uy * uy, b = 2 * (fx * ux + fy * uy), k = fx * fx + fy * fy - r * r;
        double disc = b * b - 4 * a * k;
        if (disc > 0)
            for (double sign : {-1., 1.}) {
                double t = (-b + sign * std::sqrt(disc)) / (2 * a);
                if (t > 0 && t < 1)
                    result.push_back(t);
            }
        return result;
    }
    double dx = c.x - e.c.x, dy = c.y - e.c.y, dist = std::hypot(dx, dy);
    if (dist < 1e-12 || dist >= e.r + r || dist <= std::abs(e.r - r))
        return result;
    double base = std::atan2(dy, dx),
           half = std::acos((e.r * e.r + dist * dist - r * r) / (2 * e.r * dist));
    for (double t : {base - half, base + half}) {
        double f = along(e, t);
        if (f > 0 && f < 1)
            result.push_back(f);
    }
    std::sort(result.begin(), result.end());
    return result;
}
// Point in the region bounded by a simple loop: crossings of a ray counted. The ray leaves
// at a slant, so it does not run along the profile's mirror line, where elements meet.
inline bool inside(const Loop &loop, Vec2 p) {
    const Vec2 u{std::cos(1.), std::sin(1.)};
    int count = 0;
    for (auto &e : loop) {
        if (!e.arc) {
            double vx = e.b.x - e.a.x, vy = e.b.y - e.a.y, den = u.x * vy - u.y * vx;
            if (std::abs(den) < 1e-15)
                continue;
            double wx = e.a.x - p.x, wy = e.a.y - p.y;
            double s = (wx * vy - wy * vx) / den, t = (wx * u.y - wy * u.x) / den;
            count += s > 0 && t >= 0 && t < 1;
            continue;
        }
        double fx = p.x - e.c.x, fy = p.y - e.c.y, b = fx * u.x + fy * u.y,
               disc = b * b - (fx * fx + fy * fy - e.r * e.r);
        if (disc <= 0)
            continue;
        for (double sign : {-1., 1.}) {
            double s = -b + sign * std::sqrt(disc);
            if (s <= 0)
                continue;
            double f = along(e, std::atan2(fy + s * u.y, fx + s * u.x));
            count += f > 0 && f < 1;
        }
    }
    return count % 2;
}
// Area of the part of the region bounded by `loop` inside the circle (c, r).
inline double overlap(const Loop &loop, Vec2 c, double r) {
    double sum = 0;
    std::vector<double> angles;
    for (auto &e : loop) {
        auto f = crossings(e, c, r);
        for (double x : f) {
            auto q = at(e, x);
            angles.push_back(std::atan2(q.y - c.y, q.x - c.x));
        }
        f.insert(f.begin(), 0);
        f.push_back(1);
        for (size_t i = 0; i + 1 < f.size(); ++i) {
            auto m = at(e, (f[i] + f[i + 1]) / 2);
            if (std::hypot(m.x - c.x, m.y - c.y) < r)
                sum += green(piece(e, f[i], f[i + 1]));
        }
    }
    if (angles.empty()) {
        // No crossings: the circle lies inside the region, the region inside the circle,
        // or they are apart.
        if (inside(loop, {c.x + r, c.y}))
            return pi * r * r;
        auto q = at(loop[0], .5);
        return std::hypot(q.x - c.x, q.y - c.y) < r ? area(loop) : 0;
    }
    std::sort(angles.begin(), angles.end());
    for (size_t i = 0; i < angles.size(); ++i) {
        double t0 = angles[i], t1 = i + 1 < angles.size() ? angles[i + 1] : angles[0] + 2 * pi;
        double mid = (t0 + t1) / 2;
        if (inside(loop, {c.x + r * std::cos(mid), c.y + r * std::sin(mid)}))
            sum += green(arc(c, r, t0, t1 - t0));
    }
    return sum;
}
// The outer loop moved by d with its vanished elements dropped. `dropped` counts them.
inline Loop outerSection(const Loop &loop, double d, int *dropped = nullptr) {
    std::vector<size_t> alive(loop.size());
    for (size_t i = 0; i < alive.size(); ++i)
        alive[i] = i;
    while (true) {
        Profile reduced;
        for (auto i : alive)
            reduced.outer.push_back(loop[i]);
        // Neighbours that were not adjacent meet where the dropped element was: offset()
        // takes the intersection nearest to the old junction, which is still on the loop.
        auto moved = offset(reduced, d).profile.outer;
        int bad = -1;
        auto n = alive.size();
        for (size_t k = 0; k < n && bad < 0; ++k) {
            auto &before = reduced.outer[k], &after = moved[k];
            if (before.arc) {
                if (!(after.r > 0 && after.sweep * before.sweep > 0 &&
                      std::abs(after.sweep - before.sweep) < pi))
                    bad = int(k);
            } else if ((before.b.x - before.a.x) * (after.b.x - after.a.x) +
                           (before.b.y - before.a.y) * (after.b.y - after.a.y) <=
                       0)
                bad = int(k);
        }
        if (bad < 0)
            return moved;
        alive.erase(alive.begin() + bad);
        if (dropped)
            ++*dropped;
        if (alive.size() < 3)
            return {};
    }
}
// Where two elements cross, as fractions along each. Points within 1e-7 mm of an element's
// end are left out: neighbours meet there, which is not a crossing.
inline std::vector<std::pair<double, double>> intersections(const Element &x, const Element &y) {
    std::vector<std::pair<double, double>> result;
    auto fraction = [](const Element &e, Vec2 q) {
        if (e.arc)
            return along(e, std::atan2(q.y - e.c.y, q.x - e.c.x));
        double dx = e.b.x - e.a.x, dy = e.b.y - e.a.y;
        return ((q.x - e.a.x) * dx + (q.y - e.a.y) * dy) / (dx * dx + dy * dy);
    };
    auto clear = [](const Element &e, Vec2 q) {
        auto s = e.start(), t = e.end();
        return std::hypot(q.x - s.x, q.y - s.y) > 1e-7 && std::hypot(q.x - t.x, q.y - t.y) > 1e-7;
    };
    auto keep = [&](Vec2 q) {
        double f = fraction(x, q), g = fraction(y, q);
        if (f > 0 && f < 1 && g > 0 && g < 1 && clear(x, q) && clear(y, q))
            result.push_back({f, g});
    };
    if (!x.arc && !y.arc) {
        double ux = x.b.x - x.a.x, uy = x.b.y - x.a.y, vx = y.b.x - y.a.x, vy = y.b.y - y.a.y;
        double den = ux * vy - uy * vx;
        if (std::abs(den) > 1e-12 * std::hypot(ux, uy) * std::hypot(vx, vy)) {
            double t = ((y.a.x - x.a.x) * vy - (y.a.y - x.a.y) * vx) / den;
            keep({x.a.x + ux * t, x.a.y + uy * t});
        }
        return result;
    }
    const Element &circle = y.arc ? y : x, &other = y.arc ? x : y;
    for (double f : crossings(other, circle.c, circle.r))
        keep(at(other, f));
    return result;
}
// True when no two elements of the loop cross.
inline bool simple(const Loop &loop) {
    for (size_t i = 0; i < loop.size(); ++i)
        for (size_t j = i + 1; j < loop.size(); ++j)
            if (!intersections(loop[i], loop[j]).empty())
                return false;
    return true;
}
// A mitred offset crosses itself once faces that were not neighbours pass each other, as
// when a neck between a notch and a fillet closes. Split at the crossings, it falls into
// simple loops: walking along it, the pieces since the last visit of a crossing close one.
inline std::vector<Loop> split(const Loop &loop) {
    auto n = loop.size();
    std::vector<std::vector<std::pair<double, int>>> cuts(n); // fraction, crossing
    int crossing = 0;
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j)
            for (auto [f, g] : intersections(loop[i], loop[j])) {
                cuts[i].push_back({f, crossing});
                cuts[j].push_back({g, crossing++});
            }
    std::vector<Loop> loops;
    Loop path;
    std::map<int, size_t> seen; // crossing -> length of the path when it was reached
    for (size_t i = 0; i < n; ++i) {
        std::sort(cuts[i].begin(), cuts[i].end());
        double from = 0;
        for (auto [f, id] : cuts[i]) {
            path.push_back(piece(loop[i], from, f));
            from = f;
            auto it = seen.find(id);
            if (it == seen.end()) {
                seen[id] = path.size();
                continue;
            }
            auto begin = it->second;
            loops.emplace_back(path.begin() + long(begin), path.end());
            path.resize(begin);
            std::erase_if(seen, [begin](auto &entry) { return entry.second >= begin; });
        }
        path.push_back(piece(loop[i], from, 1));
    }
    loops.push_back(path);
    return loops;
}
// The outer section's material: the split loops that run counterclockwise. The clockwise
// ones are where the offset folded over. `nested` reports a loop inside another, which
// would need winding numbers; this profile has none.
inline std::vector<Loop> outerSections(const Loop &loop, double d, int *dropped = nullptr,
                                       bool *nested = nullptr) {
    auto loops = split(outerSection(loop, d, dropped));
    if (nested) {
        *nested = false;
        for (auto &a : loops)
            for (auto &b : loops)
                if (&a != &b && !a.empty() && !b.empty())
                    *nested = *nested || inside(b, at(a[0], .5));
    }
    std::vector<Loop> result;
    for (auto &l : loops)
        if (area(l) > 0)
            result.push_back(l);
    return result;
}
// Section area (mm^2) at offset d (d < 0: away from the material); NaN when the oracle
// cannot tell.
inline double sectionArea(const Profile &p, double d, int *dropped = nullptr) {
    bool nested = false;
    auto loops = outerSections(p.outer, d, dropped, &nested);
    if (nested)
        return std::nan("");
    double total = 0;
    for (auto &outer : loops) {
        total += area(outer);
        for (auto &h : p.holes) {
            double r = h[0].r + d;
            if (r > 0)
                total -= overlap(outer, h[0].c, r);
        }
    }
    return total;
}
// Volume (mm^3) of one drafted direction through any section changes: adaptive Simpson
// on the section area, which has kinks where the sections change shape.
inline double sweptVolume(const Profile &p, double depth, double angle, bool outward) {
    double slope = std::tan(angle) * (outward ? -1 : 1);
    auto a = [&](double h) { return sectionArea(p, h * slope); };
    auto simpson = [](double fa, double fm, double fb, double w) {
        return (fa + 4 * fm + fb) * w / 6;
    };
    auto recurse = [&](auto &self, double lo, double hi, double flo, double fmid, double fhi,
                       double whole, double tolerance, int level) -> double {
        double mid = (lo + hi) / 2, fl = a((lo + mid) / 2), fr = a((mid + hi) / 2);
        double left = simpson(flo, fl, fmid, mid - lo), right = simpson(fmid, fr, fhi, hi - mid);
        if (level > 30 || std::abs(left + right - whole) <= 15 * tolerance)
            return left + right + (left + right - whole) / 15;
        return self(self, lo, mid, flo, fl, fmid, left, tolerance / 2, level + 1) +
               self(self, mid, hi, fmid, fr, fhi, right, tolerance / 2, level + 1);
    };
    double total = 0;
    const int pieces = 64; // start fine enough that no kink hides between samples
    for (int i = 0; i < pieces; ++i) {
        double lo = depth * i / pieces, hi = depth * (i + 1) / pieces;
        double flo = a(lo), fmid = a((lo + hi) / 2), fhi = a(hi);
        total +=
            recurse(recurse, lo, hi, flo, fmid, fhi, simpson(flo, fmid, fhi, hi - lo), 1e-7, 0);
    }
    return total;
}
// The sketch on the Front Plane (metres): points, lines, arcs and the hole circles.
inline cad::sketch::Sketch sketch(const Profile &p) {
    cad::sketch::Sketch s;
    s.name = "Sketch1";
    auto metres = [](Vec2 v) { return Vec2{v.x * mm, v.y * mm}; };
    // Line ends are shared points; arc ends follow from centre, radius and angles.
    std::map<size_t, QString> junctions;
    auto n = p.outer.size();
    auto junction = [&](size_t i) {
        i %= n;
        if (!junctions.count(i))
            junctions[i] = s.point(metres(p.outer[i].start()));
        return junctions[i];
    };
    for (size_t i = 0; i < n; ++i) {
        auto &e = p.outer[i];
        if (e.arc) {
            // Sketch arcs run counterclockwise from `start`.
            double start = e.sweep > 0 ? e.t0 : e.t0 + e.sweep;
            s.arc(s.point(metres(e.c)), e.r * mm, start, std::abs(e.sweep));
        } else
            s.line(junction(i), junction(i + 1));
    }
    for (auto &h : p.holes)
        s.circle(s.point(metres(h[0].c)), h[0].r * mm);
    return s;
}
} // namespace course_t5
