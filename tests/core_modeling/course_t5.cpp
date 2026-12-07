// CM5.e.1: the actual T5 Tutorial 1 model (training T5, Figures 5-1, 5-2, 5-15 and 5-30)
// through the exact engine, checked against the kernel-free oracle in CourseT5.hpp.
#include "CourseT5.hpp"
#include "ModelingFixture.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include "geometry/occt/Part.hpp"
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <QCoreApplication>
#include <QSet>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Pln.hxx>
#include <iomanip>
using namespace cad;
using namespace modeling_fixture;
namespace {
using course_t5::mm;
using course_t5::rad;
// Area (mm^2) of the body's section by the plane z = height (mm). The sketch is on the
// Front Plane, so Direction 1 is +z.
double planeSection(const TopoDS_Shape &shape, const gp_Pln &plane) {
    auto face = BRepBuilderAPI_MakeFace(plane, -500, 500, -500, 500).Face();
    BRepAlgoAPI_Common common(shape, face);
    CHECK(common.IsDone() && !common.HasErrors());
    GProp_GProps g;
    BRepGProp::SurfaceProperties(common.Shape(), g);
    return g.Mass();
}
double sectionArea(const TopoDS_Shape &shape, double height) {
    return planeSection(shape, gp_Pln(gp_Pnt(0, 0, height), gp_Dir(0, 0, 1)));
}
// Boss-Extrude1 as the course defines it: Direction 1 Blind 10 mm with the given draft,
// Direction 2 Blind 15 mm without draft.
QCborMap bossExtrude(const sketch::Sketch &s, double draft, bool outward) {
    auto f = extrude(s.id);
    f.insert(QStringLiteral("direction1"), blind(10 * mm, draft, outward));
    f.insert(QStringLiteral("direction2"), blind(15 * mm));
    return f;
}
QCborMap measure(const model::SupportDefinition &d, const QCborMap &f) {
    return geometry::evaluateModeling(d, QCborArray{f}).part.measure(0);
}
void bounds(const QCborMap &m, sketch::Vec3 low, sketch::Vec3 high, double tolerance) {
    for (int i = 0; i < 3; ++i) {
        near(m.value("minimum_m").toArray()[i].toDouble(), low[i] * mm, tolerance);
        near(m.value("maximum_m").toArray()[i].toDouble(), high[i] * mm, tolerance);
    }
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        auto profile = course_t5::tutorial1();
        // The oracle closes the outer loop and reproduces the course dimensions.
        auto &outer = profile.outer;
        for (size_t i = 0; i < outer.size(); ++i) {
            auto end = outer[i].end(), next = outer[(i + 1) % outer.size()].start();
            CHECK(std::hypot(end.x - next.x, end.y - next.y) < 1e-9);
        }
        const double area = course_t5::area(profile);
        std::cout << std::setprecision(12) << "T5 Tutorial 1 profile area " << area << " mm^2\n";
        CHECK(area > 0);
        auto s = course_t5::sketch(profile);
        auto d = base({s});

        // Without draft, Direction 1 (10 mm) and Direction 2 (15 mm) make a 25 mm prism.
        auto prism = measure(d, bossExtrude(s, 0, false));
        near(prism.value("volume_m3").toDouble(), area * 25 * 1e-9, area * 25 * 1e-9 * 1e-9);
        const double capTop = 69 * std::sin(rad(30)) + 13;
        bounds(prism, {-90, -capTop, -15}, {82, capTop, 10}, 1e-9);

        // A draft the profile can take without a section changing shape: inward and
        // outward 10 degrees over 10 mm. The oracle integrates the offset sections.
        for (bool outward : {false, true}) {
            bool valid = false;
            double drafted = course_t5::draftedVolume(profile, 10, rad(10), outward, &valid);
            CHECK(valid);
            auto m = measure(d, bossExtrude(s, rad(10), outward));
            double expected = (drafted + area * 15) * 1e-9;
            std::cout << (outward ? "outward" : "inward") << " 10 deg: oracle " << expected
                      << " m^3, engine " << m.value("volume_m3").toDouble() << " m^3\n";
            near(m.value("volume_m3").toDouble(), expected, expected * 1e-7);
            // The draft acts on Direction 1 only: the 15 mm side keeps the sketch outline.
            double grow = outward ? 10 * std::tan(rad(10)) : 0;
            bounds(m, {-90 - grow, -capTop - grow, -15}, {82 + grow, capTop + grow, 10}, 1e-7);
        }

        // The course feature: 35 degrees, inward (the course states that the taper is inward
        // unless Draft outward is chosen, and the tutorial does not choose it). Each face
        // moves 10 tan 35 = 7.0 mm. The sections change shape: the diameter 15 holes reach
        // the R13 slot ends at 2.75 mm (3.93 mm high), the fork-arm tip faces vanish at
        // 5.61 mm (8.0 mm high), and the hub hole meets the R19 boss at 6.25 mm (8.93 mm
        // high). Figure 5-1 shows that the feature builds.
        bool valid = true;
        course_t5::draftedVolume(profile, 10, rad(35), false, &valid);
        CHECK(!valid);
        auto first = [&](bool outward) {
            double low = 0, high = 10;
            for (int i = 0; i < 60; ++i) {
                double h = (low + high) / 2;
                (course_t5::offset(profile, h * std::tan(rad(35)) * (outward ? -1 : 1)).valid
                     ? low
                     : high) = h;
            }
            return low;
        };
        std::cout << "35 deg inward: first section change at " << first(false) << " mm\n";
        near(first(false), 2.75 / std::tan(rad(35)), 1e-6);
        std::cout << "35 deg outward: first section change at " << first(true) << " mm\n";
        // Outward the four R5 fillets between the bar and the slot collapse at 5 mm (7.14 mm
        // high) and the hub hole closes at 6.5 mm (9.28 mm high).
        near(first(true), 5 / std::tan(rad(35)), 1e-6);

        // Past those events the drafted faces keep their sharp edges: a face that vanishes
        // is dropped and its neighbours meet, and a hole that reaches the wall opens it.
        // Inward, the neck between the notch apex and each R5 bar fillet also closes: the
        // apex mitre reaches the fillet just as the arm-tip faces vanish (both near 5.61 mm,
        // 8.0 mm high), so the fork-arm tips stand apart in the top sections.
        const double slope = std::tan(rad(35));
        double neckLow = 0, neckHigh = 10;
        for (int i = 0; i < 60; ++i) {
            double h = (neckLow + neckHigh) / 2;
            (course_t5::simple(course_t5::outerSection(profile.outer, h * slope)) ? neckLow
                                                                                  : neckHigh) = h;
        }
        std::cout << "35 deg inward: neck closes at " << neckLow << " mm\n";
        CHECK(neckLow > 7.9 && neckLow < 8.1);
        // At the top (offset 10 tan 35 = 7.0 mm) the outer section is the main body and,
        // inward, the two arm tips; the two arm-tip faces have gone inward and the four
        // fillets outward.
        for (bool outward : {false, true}) {
            int dropped = 0;
            bool nested = true;
            auto top = course_t5::outerSections(profile.outer, 10 * slope * (outward ? -1 : 1),
                                                &dropped, &nested);
            CHECK(dropped == (outward ? 4 : 2));
            CHECK(!nested);
            CHECK(top.size() == (outward ? 1u : 3u));
            for (auto &loop : top)
                CHECK(course_t5::simple(loop));
        }
        for (bool outward : {false, true}) {
            const char *name = outward ? "outward" : "inward";
            auto intent = bossExtrude(s, rad(35), outward);
            auto result = geometry::evaluateModeling(d, QCborArray{intent});
            CHECK(result.part.bodies.size() == 1);
            auto &shape = result.part.bodies[0].shape;
            auto m = result.part.measure(0);
            double expected =
                (course_t5::sweptVolume(profile, 10, rad(35), outward) + area * 15) * 1e-9;
            std::cout << name << " 35 deg: oracle " << expected << " m^3, engine "
                      << m.value("volume_m3").toDouble() << " m^3\n";
            near(m.value("volume_m3").toDouble(), expected, expected * 1e-7);
            // Sections before and after each event, and one in the undrafted Direction 2.
            auto heights = outward ? std::vector{5., 8., 9.5} : std::vector{2., 5., 8.5, 9.5};
            for (double h : heights) {
                double oracle = course_t5::sectionArea(profile, h * slope * (outward ? -1 : 1));
                double engine = sectionArea(shape, h);
                std::cout << "  section at " << h << " mm: oracle " << oracle << ", engine "
                          << engine << " mm^2\n";
                near(engine, oracle, area * 1e-7);
            }
            near(sectionArea(shape, -7.5), area, area * 1e-7);
            // Every drafted side face of Direction 1 is recorded as modified from a wall, so
            // references to the walls follow the draft.
            QSet<QString> traced;
            for (auto record : result.part.history)
                for (auto token : record.toMap().value("modified").toArray())
                    traced.insert(token.toString());
            int sides = 0;
            for (TopExp_Explorer f(shape, TopAbs_FACE); f.More(); f.Next()) {
                BRepAdaptor_Surface surface(TopoDS::Face(f.Current()));
                Bnd_Box box;
                BRepBndLib::Add(f.Current(), box);
                double x0, y0, z0, x1, y1, z1;
                box.Get(x0, y0, z0, x1, y1, z1);
                bool cap = surface.GetType() == GeomAbs_Plane &&
                           std::abs(surface.Plane().Axis().Direction().Z()) > 1 - 1e-9;
                if (cap || z0 < -1e-3)
                    continue;
                ++sides;
                CHECK(traced.contains(kernel::topologyToken(f.Current())));
            }
            std::cout << "  " << sides << " drafted side faces, all traced\n";
            CHECK(sides > 0);
            // Accept replays the feature and requires the same provenance. Boolean history
            // lists once followed OCCT map order, which changed between evaluations.
            auto provenance = QCborValue(result.modelingProvenance).toCbor();
            for (int again = 0; again < 3; ++again)
                CHECK(
                    QCborValue(geometry::evaluateModeling(d, QCborArray{intent}).modelingProvenance)
                        .toCbor() == provenance);
            std::cout << "  provenance identical over 4 evaluations\n";
            // Outward every extreme of the outline lies on a convex arc or a line, so the top
            // grows by 10 tan 35 in x and y. Inward the base section is the widest.
            double grow = outward ? 10 * slope : 0;
            bounds(m, {-90 - grow, -capTop - grow, -15}, {82 + grow, capTop + grow, 10}, 1e-7);
        }

        // T5 Tutorial 2 (Figures 5-40 to 5-44): the stepped section revolved 270 degrees about
        // the horizontal centreline. The course's own section properties check the profile:
        // area 3100.00 mm^2, centroid (-54.84, 35.65). Pappus gives the volume, and each
        // plane x = constant cuts 270-degree annular sectors between the section's radii.
        auto steps = course_t5::tutorial2();
        double sx = 0, sy = 0;
        for (auto &e : steps.outer) {
            double c = e.a.x * e.b.y - e.b.x * e.a.y;
            sx += (e.a.x + e.b.x) * c;
            sy += (e.a.y + e.b.y) * c;
        }
        const double stepArea = course_t5::area(steps);
        near(stepArea, 3100, 1e-9);
        near(sx / (6 * stepArea), -54.84, .005);
        near(sy / (6 * stepArea), 35.65, .005);
        auto s2 = course_t5::sketch(steps);
        auto centreline = s2.line(s2.point({-.13, 0}, true), s2.point({.06, 0}, true), true);
        auto revolve = extrude(s2.id);
        revolve.insert(QStringLiteral("kind"), "Revolve");
        revolve.insert(QStringLiteral("axis"),
                       support_fixture::ref(s2.id, "Curve", centreline).map());
        revolve.insert(QStringLiteral("direction1"),
                       fields({{"mode", "Blind"}, {"value", 1.5 * course_t5::pi}}));
        auto revolved = geometry::evaluateModeling(base({s2}), QCborArray{revolve});
        CHECK(revolved.part.bodies.size() == 1);
        auto rm = revolved.part.measure(0);
        double pappus = 1.5 * course_t5::pi * (sy / 6) * 1e-9;
        std::cout << "revolve 270 deg: Pappus " << pappus << " m^3, engine "
                  << rm.value("volume_m3").toDouble() << " m^3\n";
        near(rm.value("volume_m3").toDouble(), pappus, pappus * 1e-9);
        // Every quarter turn is reached, so y and z span the largest radius both ways.
        bounds(rm, {-120, -85, -85}, {45, 85, 85}, 1e-9);
        for (double x : {-100., -50., 20.}) {
            std::vector<double> ys; // where the section's edges cross x
            for (auto &e : steps.outer)
                if ((e.a.x < x) != (e.b.x < x))
                    ys.push_back(e.a.y);
            std::sort(ys.begin(), ys.end());
            double sector = 0;
            for (size_t i = 0; i + 1 < ys.size(); i += 2)
                sector += .75 * course_t5::pi * (ys[i + 1] * ys[i + 1] - ys[i] * ys[i]);
            double engine = planeSection(revolved.part.bodies[0].shape,
                                         gp_Pln(gp_Pnt(x, 0, 0), gp_Dir(1, 0, 0)));
            std::cout << "  x = " << x << ": sectors " << sector << ", engine " << engine
                      << " mm^2\n";
            near(engine, sector, sector * 1e-9);
        }

        // T5 Tutorial 3 (Figures 5-47 and 5-48): the closed outer loop, Mid Plane 20 mm, thin
        // One-Direction 3 mm, reversed from outward to inward. The wall is the loop minus its
        // inward 3 mm offset; every corner is convex or tangent, so that offset is plain.
        auto hooks = course_t5::tutorial3();
        for (size_t i = 0; i < hooks.outer.size(); ++i) {
            auto end = hooks.outer[i].end(),
                 next = hooks.outer[(i + 1) % hooks.outer.size()].start();
            CHECK(std::hypot(end.x - next.x, end.y - next.y) < 1e-9);
        }
        auto cavity = course_t5::offset(hooks, 3);
        CHECK(cavity.valid);
        const double wall = course_t5::area(hooks) - course_t5::area(cavity.profile);
        std::cout << "T5 Tutorial 3 loop area " << course_t5::area(hooks) << " mm^2, wall " << wall
                  << " mm^2\n";
        auto s3 = course_t5::sketch(hooks);
        auto thin = extrude(s3.id);
        auto midplane = blind(20 * mm);
        midplane.insert(QStringLiteral("mode"), "Midplane");
        thin.insert(QStringLiteral("direction1"), midplane);
        thin.insert(QStringLiteral("thin"),
                    fields({{"mode", "OneDirection"}, {"thickness", 3 * mm}, {"reverse", false}}));
        auto thinResult = geometry::evaluateModeling(base({s3}), QCborArray{thin});
        CHECK(thinResult.part.bodies.size() == 1);
        auto &thinShape = thinResult.part.bodies[0].shape;
        auto tm = thinResult.part.measure(0);
        std::cout << "thin: oracle " << wall * 20e-9 << " m^3, engine "
                  << tm.value("volume_m3").toDouble() << " m^3\n";
        near(tm.value("volume_m3").toDouble(), wall * 20e-9, wall * 20e-9 * 1e-9);
        for (double z : {-9.5, 0., 6.})
            near(sectionArea(thinShape, z), wall, wall * 1e-9);
        // Mid Plane: 10 mm each side. The wall stays inside the sketch outline.
        bounds(tm, {-48, -18, -10}, {48, std::sqrt(18. * 18 - 16), 10}, 1e-9);
        // The 3 mm walls, probed 1.5 mm in from each face; the gaps between them are empty.
        auto in = [&](double x, double y) {
            return BRepClass3d_SolidClassifier(thinShape, gp_Pnt(x, y, 0), 1e-7).State() ==
                   TopAbs_IN;
        };
        CHECK(in(0, -16.5) && !in(0, -10.5) && in(0, -4.5));     // bridge: 15 thick
        CHECK(in(30, -16.5) && !in(30, -13.5) && in(30, -10.5)); // hook: R9 to R18
        CHECK(!in(30, 0) && !in(0, 0));                          // bore and middle
        CHECK(in(35.5, 11) && !in(30, 12));                      // beside the slot; slot
    });
}
