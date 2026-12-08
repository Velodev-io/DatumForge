// CM5.e.1: the actual T6 Tutorial 1 model up to its fourth feature and T6 Tutorial 2's first
// two features, through the exact engine, checked against closed-form areas and volumes. The
// course sketches and dimensions are in CourseT6.hpp. Tutorial 1's third and fourth features
// reuse one sketch with different selected contours; Tutorial 2 cuts an open line on both
// sides.
#include "CourseT6.hpp"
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
using course_t6::mm;
QCborMap use(QString entity, double from = 0, double to = 1, bool reverse = false) {
    return fields({{"entity", entity}, {"from", from}, {"to", to}, {"reverse", reverse}});
}
QCborMap regions(QString sketch, QCborArray loops) {
    return fields({{"sketch", sketch},
                   {"mode", "SelectedRegions"},
                   {"regions", QCborArray{QCborValue(loops)}}});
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
    auto t = course_t6::tutorial2();
    auto &base1 = t.base, &line = t.cut;
    auto d = base({base1, line});
    auto f1 = extrude(base1.id);
    f1.insert(QStringLiteral("direction1"), midplane(100 * mm));
    auto cut = extrude(line.id, "Cut", body(f1.value("id").toString()));
    QCborArray uses;
    for (auto &e : line.entities)
        if (e.kind == "Line")
            uses.append(use(e.id));
    CHECK(uses.size() == 1);
    cut.insert(QStringLiteral("profile"),
               fields({{"sketch", line.id},
                       {"mode", "OpenChains"},
                       {"regions", QCborArray{QCborValue(QCborArray{QCborValue(uses)})}}}));
    auto through = fields({{"mode", "ThroughAll"}, {"draft", blind().value("draft")}});
    cut.insert(QStringLiteral("direction1"), through);
    // The face normal points out of the part; the cut goes into it.
    cut.insert(QStringLiteral("reverse"), true);

    const double whole = t.whole, corner = t.corner;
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
        auto t = course_t6::tutorial1();
        const double a3 = t.a3, a4 = t.a4;
        auto &s1 = t.s1, &s2 = t.s2, &s3 = t.s3;
        auto &outer = t.outer, &inner = t.inner, &bottom = t.bottom, &rightSide = t.rightSide,
             &leftSide = t.leftSide;
        // The bottom contour: up the right line, clockwise along the lower half of the 50
        // circle (its parameter interval 0.5 to 1, reversed), down the left line.
        auto contour = regions(
            s3.id, QCborArray{QCborValue(QCborArray{use(bottom), use(rightSide),
                                                    use(outer, .5, 1, true), use(leftSide)})});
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
        const std::vector<double> volumes{t.volume(1), t.volume(2), t.volume(3), t.volume(4)};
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
