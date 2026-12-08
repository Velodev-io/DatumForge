// CM5.e: the T6 course sketches (training T6 "Reference Geometry"), shared by the exact
// engine test (course_t6.cpp) and the native course replay (workflow_contracts_cm5.cpp).
// Dimensions from the course, millimetres; sketches in metres.
//
// Tutorial 1 (pages 5-12, Figures 6-5 to 6-13), all on the Right Plane:
//  1. diameter 56 and 32 circles at the origin, Mid Plane 70;
//  2. the R28 edge converted, lines 50 apart up to a line 40 above the origin, Mid Plane 62;
//  3. and 4. one sketch: diameter 50 and 25 circles 110 above the origin, lines tangent to the
//     50 circle down to a line 40 above the origin. Its bottom contour is extruded Mid Plane
//     18; the ring between the circles Direction 1 Blind 12, Direction 2 Blind 34.
//
// Tutorial 2 (pages 26-28, Figures 6-29 to 6-32):
//  1. Front Plane: a 60 bottom line, 45-degree lines up 10 to a 40 wide upright 50 high,
//     Mid Plane 100.
//  2. On the right planar face (x = +20): one line from 30 below the top at the face's left
//     end to 30 along the top edge, Extruded Cut Through All into the part.
#pragma once
#include "sketch/Sketch.hpp"
#include <cmath>
#include <numbers>
namespace course_t6 {
constexpr double pi = std::numbers::pi, mm = 1e-3;
// Right Plane: normal +X, sketch horizontal -Z, vertical +Y.
inline const cad::sketch::Frame right{{0, 0, 0}, {0, 0, -1}, {0, 1, 0}};

struct Tutorial1 {
    cad::sketch::Sketch s1, s2, s3;
    // Sketch 3 curves.
    QString outer, inner, bottom, rightSide, leftSide;
    // Closed-form section areas (mm^2). a3 and a4 follow sketch 3's two edited dimensions.
    double a1 = pi * (28 * 28 - 16 * 16);
    double a2 = 50 * 40 - (25 * std::sqrt(28. * 28 - 25 * 25) + 28 * 28 * std::asin(25. / 28));
    double a3 = 0, a4 = 0;
    // Volume after each feature (mm^3).
    double volume(int features) const {
        const double v[] = {70 * a1, 62 * a2, 18 * a3, 46 * a4};
        double total = 0;
        for (int i = 0; i < features; ++i)
            total += v[i];
        return total;
    }
};
// `height` is the 110 from the origin to the circles' centre and `hole` the radius of the
// diameter 25 circle. CM5.e.3 edits both; the defaults are the course values.
inline Tutorial1 tutorial1(double height = 110, double hole = 12.5) {
    Tutorial1 t;
    t.a3 = 50 * (height - 40) - pi * 25 * 25 / 2;
    t.a4 = pi * (25 * 25 - hole * hole);
    t.s1.name = "Sketch1";
    t.s1.frame = right;
    t.s1.circle(t.s1.point({0, 0}), 28 * mm);
    t.s1.circle(t.s1.point({0, 0}), 16 * mm);

    // The converted R28 edge is the arc between the two 50-apart lines.
    t.s2.name = "Sketch2";
    t.s2.frame = right;
    const double meet = std::sqrt(28. * 28 - 25 * 25), t0 = std::atan2(meet, 25.);
    auto r0 = t.s2.point({25 * mm, meet * mm}), r1 = t.s2.point({25 * mm, 40 * mm}),
         l1 = t.s2.point({-25 * mm, 40 * mm}), l0 = t.s2.point({-25 * mm, meet * mm});
    t.s2.line(r0, r1);
    t.s2.line(r1, l1);
    t.s2.line(l1, l0);
    t.s2.arc(t.s2.point({0, 0}), 28 * mm, t0, pi - 2 * t0);

    t.s3.name = "Sketch3";
    t.s3.frame = right;
    auto centre = t.s3.point({0, height * mm});
    t.outer = t.s3.circle(centre, 25 * mm);
    t.inner = t.s3.circle(centre, hole * mm);
    auto b0 = t.s3.point({-25 * mm, 40 * mm}), b1 = t.s3.point({25 * mm, 40 * mm}),
         t1 = t.s3.point({25 * mm, height * mm}), tl = t.s3.point({-25 * mm, height * mm});
    t.bottom = t.s3.line(b0, b1);
    t.rightSide = t.s3.line(b1, t1);
    t.leftSide = t.s3.line(tl, b0);
    return t;
}

struct Tutorial2 {
    cad::sketch::Sketch base, cut;
    // The section is a 60/40 trapezoid 10 high under a 40 x 50 upright (mm^2), 100 long.
    double whole = 0;
    // The cut removes the 30 x 30 corner triangle across the 40 mm upright (mm^3).
    double corner = 0;
};
// `upright` is the 40 width of the upright and `length` the Mid Plane 100. The 45-degree
// lines keep the bottom line 20 wider than the upright. CM5.e.3 edits both; the defaults are
// the course values.
inline Tutorial2 tutorial2(double upright = 40, double length = 100) {
    Tutorial2 t;
    const double half = upright / 2;
    t.whole = ((2 * upright + 20) / 2. * 10 + upright * 50) * length;
    t.corner = 30 * 30 / 2. * upright;
    t.base.name = "Sketch1";
    t.base.polyline({{-(half + 10) * mm, 0},
                     {(half + 10) * mm, 0},
                     {half * mm, 10 * mm},
                     {half * mm, 60 * mm},
                     {-half * mm, 60 * mm},
                     {-half * mm, 10 * mm}},
                    true);
    // The sketch plane is the right face's plane, x = +20, seen from +X: u = -Z, v = +Y.
    // The face's left end in that view is z = +50, so u = -50.
    t.cut.name = "Sketch2";
    t.cut.frame = {{half * mm, 0, 0}, {0, 0, -1}, {0, 1, 0}};
    t.cut.polyline({{-length / 2 * mm, 30 * mm}, {(30 - length / 2) * mm, 60 * mm}}, false);
    return t;
}
} // namespace course_t6
