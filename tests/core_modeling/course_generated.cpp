// CM5.e.1 generated examples for the three CM5 variants that have no dimensioned course
// example: open thin extrude (CM-142), thin revolve (CM-143) and standalone draft (CM-148).
// These are NOT course models. T5 describes open thin and thin revolve in text only, and T8
// names draft only in its overview. Each example reuses a course outline so the geometry is
// course-like, and each is checked against a kernel-free oracle:
//  - open thin extrude: the T6 Tutorial 2 base outline without its bottom line, as an open
//    chain on the Front Plane, Mid Plane 100;
//  - thin revolve: the upper stepped edge of the T5 Tutorial 2 section, as an open chain,
//    revolved about the horizontal centreline;
//  - standalone draft: the T6 Tutorial 2 base, both end faces drafted about the Top Plane.
//
// Oracle for the thin cases: the band between the chain and its one-sided mitred offsets
// (the engine joins sharp corners by intersection and closes the ends with straight caps), as
// an exact polygon. Shoelace gives its area, and its first moment gives Pappus volumes.
#include "ModelingFixture.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <QCoreApplication>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <cmath>
#include <iomanip>
#include <numbers>
using namespace cad;
using namespace modeling_fixture;
namespace {
constexpr double pi = std::numbers::pi, mm = 1e-3;
struct P {
    double x, y;
};
// Unit normal to the left of segment i (travel from c[i] to c[i + 1]).
P leftNormal(const std::vector<P> &c, size_t i) {
    double dx = c[i + 1].x - c[i].x, dy = c[i + 1].y - c[i].y, l = std::hypot(dx, dy);
    return {-dy / l, dx / l};
}
// The mitred offset of an open chain, d to the left of travel (d < 0: to the right). Ends are
// offset along their segment normal, so the caps are square.
std::vector<P> offset(const std::vector<P> &c, double d) {
    std::vector<P> o;
    for (size_t i = 0; i < c.size(); ++i) {
        if (i == 0 || i + 1 == c.size()) {
            auto n = leftNormal(c, i == 0 ? 0 : i - 1);
            o.push_back({c[i].x + d * n.x, c[i].y + d * n.y});
        } else {
            auto a = leftNormal(c, i - 1), b = leftNormal(c, i);
            double k = d / (1 + a.x * b.x + a.y * b.y);
            o.push_back({c[i].x + k * (a.x + b.x), c[i].y + k * (a.y + b.y)});
        }
    }
    return o;
}
// The band from `left` on the left of travel to `right` on the right, as one polygon.
std::vector<P> band(const std::vector<P> &c, double left, double right) {
    auto polygon = offset(c, left);
    auto other = offset(c, -right);
    polygon.insert(polygon.end(), other.rbegin(), other.rend());
    return polygon;
}
// Area and first moment about the x axis (integral of y dA), both made positive.
std::pair<double, double> areaMoment(const std::vector<P> &p) {
    double a = 0, my = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        auto &s = p[i];
        auto &t = p[(i + 1) % p.size()];
        double cross = s.x * t.y - t.x * s.y;
        a += cross / 2;
        my += cross * (s.y + t.y) / 6;
    }
    return a < 0 ? std::pair{-a, -my} : std::pair{a, my};
}
double length(const std::vector<P> &c) {
    double l = 0;
    for (size_t i = 0; i + 1 < c.size(); ++i)
        l += std::hypot(c[i + 1].x - c[i].x, c[i + 1].y - c[i].y);
    return l;
}
QCborMap openChain(const QString &sketch, const QStringList &lines) {
    QCborArray uses;
    for (auto &id : lines)
        uses.append(fields({{"entity", id}, {"from", 0.}, {"to", 1.}, {"reverse", false}}));
    return fields({{"sketch", sketch},
                   {"mode", "OpenChains"},
                   {"regions", QCborArray{QCborValue(QCborArray{QCborValue(uses)})}}});
}
QCborMap midplane(double depth) {
    auto d = blind(depth);
    d.insert(QStringLiteral("mode"), "Midplane");
    return d;
}
QCborMap thin(QString mode, double t1, double t2 = 0, bool reverse = false) {
    if (mode == "TwoDirection")
        return fields({{"mode", mode}, {"thickness1", t1 * mm}, {"thickness2", t2 * mm}});
    if (mode == "Midplane")
        return fields({{"mode", mode}, {"thickness", t1 * mm}});
    return fields({{"mode", mode}, {"thickness", t1 * mm}, {"reverse", reverse}});
}
double planeSection(const TopoDS_Shape &shape, const gp_Pln &plane) {
    auto face = BRepBuilderAPI_MakeFace(plane, -500, 500, -500, 500).Face();
    BRepAlgoAPI_Common common(shape, face);
    CHECK(common.IsDone());
    GProp_GProps g;
    BRepGProp::SurfaceProperties(common.Shape(), g);
    return g.Mass();
}
struct Result {
    double volume; // mm^3
    QCborMap measure;
    TopoDS_Shape shape;
};
Result evaluate(const model::SupportDefinition &d, const QCborArray &intents) {
    auto r = geometry::evaluateModeling(d, intents);
    CHECK(r.part.bodies.size() == 1);
    auto m = r.part.measure(0);
    return {m.value("volume_m3").toDouble() * 1e9, m, r.part.bodies[0].shape};
}
double bound(const QCborMap &m, const char *key, int axis) {
    return m.value(QString::fromLatin1(key)).toArray()[axis].toDouble() / mm;
}

// CM-142: the T6 Tutorial 2 outline without its 60 mm bottom line, as an open chain.
void openThinExtrude() {
    const std::vector<P> chain{{-30, 0}, {-20, 10}, {-20, 60}, {20, 60}, {20, 10}, {30, 0}};
    sketch::Sketch s;
    s.name = "Open outline";
    std::vector<sketch::Vec2> points;
    for (auto &p : chain)
        points.push_back({p.x * mm, p.y * mm});
    auto lines = s.polyline(points, false);
    auto d = base({s});
    auto f = extrude(s.id);
    f.insert(QStringLiteral("profile"), openChain(s.id, lines));
    f.insert(QStringLiteral("direction1"), midplane(100 * mm));

    // A second, independent form for the one-sided band: L d - d^2 sum tan(turn / 2), with
    // each turn signed positive towards the offset side. Travelling from (-30, 0), the turns
    // are +45, -90, -90, +45 degrees (left positive).
    const double L = length(chain), turns = 2 * std::tan(pi / 8) - 2 * std::tan(pi / 4);
    std::cout << std::setprecision(12) << "open chain length " << L << " mm\n";
    struct Case {
        const char *name;
        QCborMap thin;
        double left, right, closed;
        double top; // highest y: the band reaches 60 + its left thickness
    };
    const double t = 2;
    std::vector<Case> cases{
        {"Midplane 2", thin("Midplane", t), 1, 1, L * t, 61},
        // Left of travel is outside the upright: the top grows to 62.
        {"OneDirection 2", thin("OneDirection", t), t, 0, L * t - t * t * turns, 62},
        {"OneDirection 2 reversed", thin("OneDirection", t, 0, true), 0, t, L * t + t * t * turns,
         60},
        {"TwoDirection 1.5 / 0.5", thin("TwoDirection", 1.5, .5), 1.5, .5,
         L * 2 - 1.5 * 1.5 * turns + .5 * .5 * turns, 61.5},
    };
    for (auto &c : cases) {
        auto area = areaMoment(band(chain, c.left, c.right)).first;
        near(area, c.closed, 1e-9);
        f.insert(QStringLiteral("thin"), c.thin);
        auto r = evaluate(d, QCborArray{f});
        double section = planeSection(r.shape, gp_Pln(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)));
        std::cout << "  " << c.name << ": band " << area << " mm^2, engine section " << section
                  << " mm^2; volume oracle " << area * 100 << ", engine " << r.volume << " mm^3\n";
        near(section, area, area * 1e-9);
        near(r.volume, area * 100, area * 100 * 1e-9);
        near(bound(r.measure, "maximum_m", 1), c.top, 1e-6);
        near(bound(r.measure, "minimum_m", 2), -50, 1e-6);
        near(bound(r.measure, "maximum_m", 2), 50, 1e-6);
    }
}

// CM-143: the upper stepped edge of the T5 Tutorial 2 section as an open chain, revolved about
// the horizontal centreline. Pappus on the exact band polygon gives the volume.
void thinRevolve() {
    const std::vector<P> chain{{45, 85},  {5, 85},   {5, 70},   {-35, 70},
                               {-35, 55}, {-75, 55}, {-75, 40}, {-120, 40}};
    sketch::Sketch s;
    s.name = "Stepped edge";
    std::vector<sketch::Vec2> points;
    for (auto &p : chain)
        points.push_back({p.x * mm, p.y * mm});
    auto lines = s.polyline(points, false);
    auto centreline = s.line(s.point({-.13, 0}, true), s.point({.06, 0}, true), true);
    auto d = base({s});
    auto f = extrude(s.id);
    f.insert(QStringLiteral("kind"), "Revolve");
    f.insert(QStringLiteral("axis"), support_fixture::ref(s.id, "Curve", centreline).map());
    f.insert(QStringLiteral("profile"), openChain(s.id, lines));
    struct Case {
        const char *name;
        QCborMap thin;
        double left, right, angle;
    };
    std::vector<Case> cases{
        {"Midplane 2, 360 deg", thin("Midplane", 2), 1, 1, 2 * pi},
        {"OneDirection 1.5, 270 deg", thin("OneDirection", 1.5), 1.5, 0, 1.5 * pi},
        {"OneDirection 1.5 reversed, 270 deg", thin("OneDirection", 1.5, 0, true), 0, 1.5,
         1.5 * pi},
    };
    for (auto &c : cases) {
        auto [area, moment] = areaMoment(band(chain, c.left, c.right));
        double pappus = c.angle * moment;
        f.insert(QStringLiteral("thin"), c.thin);
        f.insert(QStringLiteral("direction1"), fields({{"mode", "Blind"}, {"value", c.angle}}));
        auto r = evaluate(d, QCborArray{f});
        std::cout << "  " << c.name << ": band " << area << " mm^2, Pappus " << pappus
                  << " mm^3, engine " << r.volume << " mm^3\n";
        near(r.volume, pappus, pappus * 1e-9);
        // The plane x = -100 cuts the 40-high step: an annular sector of the band's radii there.
        // Travel is along -x there, so the left of travel is -y.
        double low = 40 - c.left, high = 40 + c.right;
        double sector = c.angle / 2 * (high * high - low * low);
        double section = planeSection(r.shape, gp_Pln(gp_Pnt(-100, 0, 0), gp_Dir(1, 0, 0)));
        near(section, sector, sector * 1e-9);
        // The largest radius is the top step's right-hand (+y) side.
        near(bound(r.measure, "maximum_m", 1), 85 + c.right, 1e-6);
    }
}

// CM-148: the T6 Tutorial 2 base (Front Plane, Mid Plane 100), both end faces (z = +-50)
// drafted 5 degrees about the Top Plane with the pull along +Y.
void standaloneDraft() {
    sketch::Sketch s;
    s.name = "Base";
    s.polyline({{-30 * mm, 0},
                {30 * mm, 0},
                {20 * mm, 10 * mm},
                {20 * mm, 60 * mm},
                {-20 * mm, 60 * mm},
                {-20 * mm, 10 * mm}},
               true);
    auto d = base({s});
    model::Datum top, pull;
    top.kind = "DatumPlane";
    top.mode = "Principal";
    top.parameters = fields({{"plane", "XZ"}});
    pull.kind = "DatumAxis";
    pull.mode = "Principal";
    pull.parameters = fields({{"axis", "Y"}});
    d.datums = {top, pull};
    d.history.append(top.id);
    d.history.append(pull.id);
    auto first = extrude(s.id);
    first.insert(QStringLiteral("direction1"), midplane(100 * mm));
    auto accepted = geometry::evaluateModeling(d, QCborArray{first});
    auto stage = first.value("id").toString();
    QCborArray faces;
    for (TopExp_Explorer face(accepted.part.stages.value(stage), TopAbs_FACE); face.More();
         face.Next()) {
        BRepAdaptor_Surface surface(TopoDS::Face(face.Current()));
        if (surface.GetType() == GeomAbs_Plane &&
            std::abs(std::abs(surface.Plane().Axis().Direction().Z()) - 1) < 1e-10) {
            auto r = support_fixture::ref(stage, "Face");
            r.topology = geometry::supportToken(face.Current());
            faces.append(r.map());
        }
    }
    CHECK(faces.size() == 2);
    const double angle = 5 * pi / 180, k = std::tan(angle);
    // At height y the section is w(y) wide (60 - 2y below 10, 40 above) and 100 -+ 2ky long.
    // Volume = 250000 -+ k (int_0^10 (60 - 2y) 2y dy + int_10^60 40 * 2y dy)
    //        = 250000 -+ k (14000 / 3 + 140000).
    const double whole = 250000, change = k * (14000. / 3 + 140000);
    for (bool outward : {false, true}) {
        auto draft = fields({{"version", 1},
                             {"id", newId()},
                             {"kind", "Draft"},
                             {"target", body(stage)},
                             {"neutral", support_fixture::ref(top.id, "Plane").map()},
                             {"pull", support_fixture::ref(pull.id, "Axis").map()},
                             {"faces", faces},
                             {"angle", angle},
                             {"outward", outward}});
        auto r = evaluate(d, QCborArray{first, draft});
        double expected = outward ? whole + change : whole - change;
        double section = planeSection(r.shape, gp_Pln(gp_Pnt(0, 30, 0), gp_Dir(0, 1, 0)));
        double expectedSection = 40 * (100 + (outward ? 2 : -2) * k * 30);
        std::cout << "  draft 5 deg " << (outward ? "outward" : "inward") << ": oracle " << expected
                  << ", engine " << r.volume << " mm^3; section at y = 30 " << section
                  << " mm^2 (oracle " << expectedSection << ")\n";
        near(r.volume, expected, whole * 1e-9);
        near(section, expectedSection, expectedSection * 1e-9);
        // The faces hinge on the neutral plane: z = +-50 at y = 0, +-(50 + 60k) at the top.
        double reach = outward ? 50 + 60 * k : 50;
        near(bound(r.measure, "maximum_m", 2), reach, 1e-6);
        near(bound(r.measure, "minimum_m", 2), -reach, 1e-6);
    }
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        std::cout << "Generated examples (not course models)\nOpen thin extrude:\n";
        openThinExtrude();
        std::cout << "Thin revolve:\n";
        thinRevolve();
        std::cout << "Standalone draft:\n";
        standaloneDraft();
    });
}
