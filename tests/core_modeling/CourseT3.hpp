#pragma once
// CM2-C: the T3 "Editing Part" tutorials (training T3, pages 2-34) as kernel-free oracles.
// Every value comes from the course text or its figures; nothing here uses the kernel.
//
// Tutorial 1 (pages 2-17, Figures 3-8, 3-9, 3-11 and 3-12): a circle of radius 40 at the
// origin, a circle of radius 10 at (60, 0) and two horizontal lines from its quadrants to the
// big circle; Trim to closest leaves the lobe (two lines and the outer half of the small
// circle); a circular pattern makes six lobes; Trim to closest removes the big circle inside
// each lobe; then six circles of radius 5 at the lobe centres and one of radius 25.
//
// Tutorial 2 (pages 17-28, Figures 3-14 to 3-23): a vertical centerline at the origin, a line
// chain from the origin 75 left, 30 up, 50 right, 70 up and right to the centerline, mirrored
// about it; circles of radius 10 at (-55, 15) and its mirror; fillets of radius 10 with
// equal radii at the four corners of Figure 3-19; equal-distance chamfers of 10 at the two
// top corners of Figure 3-22.
//
// Tutorial 3 (pages 28-34, Figures 3-25 to 3-28): a line chain from the origin 15 right, 20
// up, 20 right, 20 down, 70 right, 20 up, 20 right, 20 down and 15 right, offset 2.5 to both
// sides with line caps, the chain made construction.
//
// Front Plane, millimetres.
#include "sketch/Sketch.hpp"
#include <cmath>
#include <numbers>
#include <vector>
namespace course_t3 {
using cad::sketch::Vec2;
constexpr double pi = std::numbers::pi;
inline Vec2 rotate(Vec2 p, double angle) {
    return {p.x * std::cos(angle) - p.y * std::sin(angle),
            p.x * std::sin(angle) + p.y * std::cos(angle)};
}
struct Segment {
    Vec2 a, b;
};
struct ArcOf {
    Vec2 centre;
    double radius = 0, sweep = 0; // sweep in radians, unsigned
};
struct CircleOf {
    Vec2 centre;
    double radius = 0;
};
struct Expected {
    std::vector<Segment> lines, construction;
    std::vector<ArcOf> arcs;
    std::vector<CircleOf> circles;
    double area = 0; // mm^2 of the region the sketch bounds
};

// Tutorial 1. The lines meet the radius 40 circle at x = sqrt(40^2 - 10^2).
inline Expected tutorial1() {
    Expected t;
    const double d = std::sqrt(1500.), alpha = std::asin(10. / 40);
    for (int k = 0; k < 6; ++k) {
        double at = k * pi / 3;
        for (double y : {10., -10.})
            t.lines.push_back({rotate({d, y}, at), rotate({60, y}, at)});
        t.arcs.push_back({rotate({60, 0}, at), 10, pi});
        t.arcs.push_back({{0, 0}, 40, pi / 3 - 2 * alpha});
        t.circles.push_back({rotate({60, 0}, at), 5});
    }
    t.circles.push_back({{0, 0}, 25});
    // The disc of radius 40, plus six lobes: the band from x = d to 60 between y = -10 and
    // 10, less the disc's segment beyond the chord x = d, plus a half disc of radius 10.
    const double segment = 1600 * std::acos(d / 40) - d * 10;
    const double lobe = 20 * (60 - d) - segment + 50 * pi;
    t.area = 1600 * pi + 6 * lobe - 6 * 25 * pi - 625 * pi;
    return t;
}

// Tutorial 2. Figure 3-23: R10 fillets at (+-75, 30) (convex) and (+-25, 30) (concave), 10 x 10
// chamfers at (+-25, 100).
inline Expected tutorial2() {
    Expected t;
    for (double s : {-1., 1.}) {
        t.lines.push_back({{s * 75, 0}, {s * 75, 20}});
        t.lines.push_back({{s * 65, 30}, {s * 35, 30}});
        t.lines.push_back({{s * 25, 40}, {s * 25, 90}});
        t.lines.push_back({{s * 25, 90}, {s * 15, 100}});
        t.arcs.push_back({{s * 65, 20}, 10, pi / 2});
        t.arcs.push_back({{s * 35, 40}, 10, pi / 2});
        t.circles.push_back({{s * 55, 15}, 10});
    }
    // The section before treatments: 150 x 30 and 50 x 70. The two convex fillets remove
    // what the two concave fillets add; each chamfer removes 50; two holes of radius 10.
    t.area = 150 * 30 + 50 * 70 - 2 * 50 - 2 * 100 * pi;
    return t;
}
// The bottom and top lines of Tutorial 2, which the course draws as one entity each (a line
// with an end on the mirror line merges with its mirror).
inline std::vector<Segment> tutorial2Spans() {
    return {{{-75, 0}, {75, 0}}, {{-15, 100}, {15, 100}}};
}

// Tutorial 3. The chain's mitred offsets at 2.5 both sides; all corners are right angles.
inline std::vector<Vec2> tutorial3Chain() {
    return {{0, 0},   {15, 0},   {15, 20},  {35, 20}, {35, 0},
            {105, 0}, {105, 20}, {125, 20}, {125, 0}, {140, 0}};
}
inline Expected tutorial3() {
    Expected t;
    auto chain = tutorial3Chain();
    const double h = 2.5;
    auto normal = [](Vec2 a, Vec2 b) {
        double l = std::hypot(b.x - a.x, b.y - a.y);
        return Vec2{-(b.y - a.y) / l, (b.x - a.x) / l};
    };
    for (double side : {1., -1.}) {
        std::vector<Vec2> offset;
        for (size_t i = 0; i < chain.size(); ++i) {
            Vec2 n{0, 0};
            if (i > 0) {
                auto m = normal(chain[i - 1], chain[i]);
                n = {n.x + m.x, n.y + m.y};
            }
            if (i + 1 < chain.size()) {
                auto m = normal(chain[i], chain[i + 1]);
                n = {n.x + m.x, n.y + m.y};
            }
            offset.push_back({chain[i].x + side * h * n.x, chain[i].y + side * h * n.y});
        }
        for (size_t i = 0; i + 1 < offset.size(); ++i)
            t.lines.push_back({offset[i], offset[i + 1]});
    }
    t.lines.push_back({{0, -h}, {0, h}});
    t.lines.push_back({{140, -h}, {140, h}});
    for (size_t i = 0; i + 1 < chain.size(); ++i)
        t.construction.push_back({chain[i], chain[i + 1]});
    // A mitred band: each segment's piece is a trapezoid whose midline is the segment.
    double length = 0;
    for (size_t i = 0; i + 1 < chain.size(); ++i)
        length += std::hypot(chain[i + 1].x - chain[i].x, chain[i + 1].y - chain[i].y);
    t.area = length * 2 * h;
    return t;
}
} // namespace course_t3
