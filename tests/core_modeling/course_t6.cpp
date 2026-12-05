// CM5.e.1: the actual T6 Tutorial 1 model up to its fourth feature (training T6
// "Reference Geometry", pages 5-12, Figures 6-5 to 6-13), through the exact engine, checked
// against closed-form areas and volumes. The third and fourth features reuse one sketch
// with different selected contours.
//
// Dimensions from the course, all on the Right Plane, millimetres:
//  1. diameter 56 and 32 circles at the origin, Mid Plane 70;
//  2. the R28 edge converted, lines 50 apart up to a line 40 above the origin, Mid Plane 62;
//  3. and 4. one sketch: diameter 50 and 25 circles 110 above the origin, lines tangent to
//     the 50 circle down to a line 40 above the origin. Its bottom contour is extruded Mid
//     Plane 18; the ring between the circles Direction 1 Blind 12, Direction 2 Blind 34.
//
// It also runs T6 Tutorial 2's first two features (pages 26-28, Figures 6-29 to 6-32): an
// open-profile cut on both sides of its line.
//  1. Front Plane: a 60 bottom line, 45-degree lines up 10 to a 40 wide upright 50 high,
//     Mid Plane 100.
//  2. On the right planar face (x = +20): one line from 30 below the top at the face's left
//     end to 30 along the top edge, Extruded Cut Through All into the part.
#include "ModelingFixture.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include "geometry/occt/ModelingProfiles.hpp"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <QCoreApplication>
#include <cmath>
#include <iomanip>
#include <numbers>
using namespace cad;
using namespace modeling_fixture;
namespace {
constexpr double pi = std::numbers::pi, mm = 1e-3;
// Right Plane: normal +X, sketch horizontal -Z, vertical +Y.
const sketch::Frame right{{0, 0, 0}, {0, 0, -1}, {0, 1, 0}};
QCborMap use(QString entity, double from = 0, double to = 1, bool reverse = false) {
    return fields({{"entity", entity}, {"from", from}, {"to", to}, {"reverse", reverse}});
}
QCborMap regions(QString sketch, QCborArray loops) {
    return fields(
        {{"sketch", sketch}, {"mode", "SelectedRegions"}, {"regions", QCborArray{loops}}});
}
QCborMap midplane(double depth) {
    auto d = blind(depth);
    d.insert(QStringLiteral("mode"), "Midplane");
    return d;
}
double volume(const model::SupportDefinition &d, const QCborArray &intents) {
    auto result = geometry::evaluateModeling(d, intents);
    CHECK(result.part.bodies.size() == 1);
    return result.part.measure(0).value("volume_m3").toDouble() * 1e9;
}
// T6 Tutorial 2, features 1 and 2.
void openCutSides() {
    sketch::Sketch base1;
    base1.name = "Sketch1";
    base1.polyline({{-30 * mm, 0},
                    {30 * mm, 0},
                    {20 * mm, 10 * mm},
                    {20 * mm, 60 * mm},
                    {-20 * mm, 60 * mm},
                    {-20 * mm, 10 * mm}},
                   true);
    // The sketch plane is the right face's plane, x = +20, seen from +X: u = -Z, v = +Y.
    // The face's left end in that view is z = +50, so u = -50.
    sketch::Sketch line;
    line.name = "Sketch2";
    line.frame = {{20 * mm, 0, 0}, {0, 0, -1}, {0, 1, 0}};
    auto chain = line.polyline({{-50 * mm, 30 * mm}, {-20 * mm, 60 * mm}}, false);
    auto d = base({base1, line});
    auto f1 = extrude(base1.id);
    f1.insert(QStringLiteral("direction1"), midplane(100 * mm));
    auto cut = extrude(line.id, "Cut", body(f1.value("id").toString()));
    QCborArray uses;
    for (auto &e : line.entities)
        if (e.kind == "Line")
            uses.append(use(e.id));
    CHECK(uses.size() == 1);
    cut.insert(QStringLiteral("profile"), fields({{"sketch", line.id},
                                                  {"mode", "OpenChains"},
                                                  {"regions", QCborArray{QCborArray{uses}}}}));
    auto through = fields({{"mode", "ThroughAll"}, {"draft", blind().value("draft")}});
    cut.insert(QStringLiteral("direction1"), through);
    // The face normal points out of the part; the cut goes into it.
    cut.insert(QStringLiteral("reverse"), true);

    // Closed forms (mm^3). The section is a 60/40 trapezoid 10 high under a 40 x 50 upright.
    const double section = (60 + 40) / 2. * 10 + 40 * 50, whole = section * 100;
    // The cut removes the 30 x 30 corner triangle across the 40 mm upright.
    const double corner = 30 * 30 / 2. * 40;
    std::cout << "T6 Tutorial 2: base " << whole << " mm^3, corner " << corner << " mm^3\n";
    near(volume(d, QCborArray{f1}), whole, whole * 1e-9);
    cut.insert(QStringLiteral("flip_side"), false);
    double kept = volume(d, QCborArray{f1, cut});
    std::cout << "default side kept " << kept << " mm^3 (closed form " << whole - corner << ")\n";
    near(kept, whole - corner, whole * 1e-9);
    // Flipped, Through All runs from the sketch plane into the part only. The flange strip
    // beyond x = +20 is never inside the cut, so the part would fall into the corner prism and
    // that strip: two bodies. A cut must leave one connected body, so it is refused.
    cut.insert(QStringLiteral("flip_side"), true);
    support_fixture::error("InvalidGeometry", [&] { volume(d, QCborArray{f1, cut}); });
    // Through All in both directions (the course's other open-cut option) also takes the
    // strip and keeps the corner prism alone.
    cut.insert(QStringLiteral("direction2"), through);
    double flipped = volume(d, QCborArray{f1, cut});
    std::cout << "flipped side, both directions, kept " << flipped << " mm^3 (closed form "
              << corner << ")\n";
    near(flipped, corner, whole * 1e-9);
    // The two sides of the line partition the part.
    cut.insert(QStringLiteral("flip_side"), false);
    double both = volume(d, QCborArray{f1, cut});
    near(both, whole - corner, whole * 1e-9);
    near(both + flipped, whole, whole * 1e-9);
    CHECK(!chain.isEmpty());
}
double faceArea(const TopoDS_Shape &shape) {
    GProp_GProps g;
    BRepGProp::SurfaceProperties(shape, g);
    return g.Mass();
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        openCutSides();
        // Closed-form section areas (mm^2).
        const double a1 = pi * (28 * 28 - 16 * 16);
        const double a2 =
            50 * 40 - (25 * std::sqrt(28. * 28 - 25 * 25) + 28 * 28 * std::asin(25. / 28));
        const double a3 = 50 * 70 - pi * 25 * 25 / 2;
        const double a4 = pi * (25 * 25 - 12.5 * 12.5);

        sketch::Sketch s1;
        s1.name = "Sketch1";
        s1.frame = right;
        s1.circle(s1.point({0, 0}), 28 * mm);
        s1.circle(s1.point({0, 0}), 16 * mm);

        // The converted R28 edge is the arc between the two 50-apart lines.
        sketch::Sketch s2;
        s2.name = "Sketch2";
        s2.frame = right;
        const double meet = std::sqrt(28. * 28 - 25 * 25), t0 = std::atan2(meet, 25.);
        auto r0 = s2.point({25 * mm, meet * mm}), r1 = s2.point({25 * mm, 40 * mm}),
             l1 = s2.point({-25 * mm, 40 * mm}), l0 = s2.point({-25 * mm, meet * mm});
        s2.line(r0, r1);
        s2.line(r1, l1);
        s2.line(l1, l0);
        s2.arc(s2.point({0, 0}), 28 * mm, t0, pi - 2 * t0);

        sketch::Sketch s3;
        s3.name = "Sketch3";
        s3.frame = right;
        auto centre = s3.point({0, 110 * mm});
        auto outer = s3.circle(centre, 25 * mm), inner = s3.circle(centre, 12.5 * mm);
        auto b0 = s3.point({-25 * mm, 40 * mm}), b1 = s3.point({25 * mm, 40 * mm}),
             t1 = s3.point({25 * mm, 110 * mm}), tl = s3.point({-25 * mm, 110 * mm});
        auto bottom = s3.line(b0, b1), rightSide = s3.line(b1, t1), leftSide = s3.line(tl, b0);
        // The bottom contour: up the right line, clockwise along the lower half of the 50
        // circle (its parameter interval 0.5 to 1, reversed), down the left line.
        auto contour =
            regions(s3.id, QCborArray{QCborArray{use(bottom), use(rightSide),
                                                 use(outer, .5, 1, true), use(leftSide)}});
        auto ring =
            regions(s3.id, QCborArray{QCborArray{use(outer)}, QCborArray{use(inner, 0, 1, true)}});
        auto solid = fields({{"mode", "Solid"}});
        auto contourArea = faceArea(geometry::modelingProfile(s3, contour, solid).shape);
        auto ringArea = faceArea(geometry::modelingProfile(s3, ring, solid).shape);
        std::cout << std::setprecision(12) << "bottom contour " << contourArea
                  << " mm^2 (closed form " << a3 << "), ring " << ringArea << " mm^2 (closed form "
                  << a4 << ")\n";
        near(contourArea, a3, a3 * 1e-9);
        near(ringArea, a4, a4 * 1e-9);

        auto d = base({s1, s2, s3});
        auto f1 = extrude(s1.id);
        f1.insert(QStringLiteral("direction1"), midplane(70 * mm));
        auto f1id = f1.value("id").toString();
        auto f2 = extrude(s2.id, "Add", body(f1id));
        f2.insert(QStringLiteral("direction1"), midplane(62 * mm));
        auto f2id = f2.value("id").toString();
        auto f3 = extrude(s3.id, "Add", body(f2id, f1id));
        f3.insert(QStringLiteral("profile"), contour);
        f3.insert(QStringLiteral("direction1"), midplane(18 * mm));
        auto f3id = f3.value("id").toString();
        auto f4 = extrude(s3.id, "Add", body(f3id, f1id));
        f4.insert(QStringLiteral("profile"), ring);
        f4.insert(QStringLiteral("direction1"), blind(12 * mm));
        f4.insert(QStringLiteral("direction2"), blind(34 * mm));

        // The profiles do not overlap in the plane, and each feature touches the body before
        // it, so every step adds its prism and keeps one body.
        const std::vector<double> volumes{70 * a1, 70 * a1 + 62 * a2, 70 * a1 + 62 * a2 + 18 * a3,
                                          70 * a1 + 62 * a2 + 18 * a3 + 46 * a4};
        QCborArray intents;
        int step = 0;
        for (auto &f : {f1, f2, f3, f4}) {
            intents.append(f);
            auto result = geometry::evaluateModeling(d, intents);
            CHECK(result.part.bodies.size() == 1);
            double v = result.part.measure(0).value("volume_m3").toDouble();
            std::cout << "after feature " << step + 1 << ": closed form "
                      << volumes[size_t(step)] * 1e-9 << " m^3, engine " << v << " m^3\n";
            near(v, volumes[size_t(step)] * 1e-9, volumes[size_t(step)] * 1e-9 * 1e-9);
            ++step;
        }
        // The fourth feature reads the sketch the third one used; the sketch is not consumed.
        CHECK(f3.value("profile").toMap().value("sketch") ==
              f4.value("profile").toMap().value("sketch"));
        auto m = geometry::evaluateModeling(d, intents).part.measure(0);
        // x: the 70 mm base (+-35) is the widest; Direction 2 of the ring reaches -34.
        // y: from the base's -28 to the top of the 50 circle at 135. z = -u: +-28.
        for (int i = 0; i < 3; ++i) {
            double low[] = {-35, -28, -28}, high[] = {35, 135, 28};
            near(m.value("minimum_m").toArray()[i].toDouble(), low[i] * mm, 1e-9);
            near(m.value("maximum_m").toArray()[i].toDouble(), high[i] * mm, 1e-9);
        }
    });
}
