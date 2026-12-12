// CM8-6-A: lifted CM8 loft/sweep restrictions and CM6 blend/pattern options, verified against
// analytical oracles on the exact worker path (evaluateModeling).
#include "ModelingFixture.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <QCoreApplication>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <cmath>
#include <numbers>

using namespace cad;
using namespace cad::geometry;
using namespace modeling_fixture;
using sketch::fields;
using support_fixture::ref;

namespace {
constexpr double pi = std::numbers::pi;

double volume(const TopoDS_Shape &s) {
    GProp_GProps g;
    BRepGProp::VolumeProperties(s, g);
    return g.Mass() * 1e-9;
}

// Distance in metres from a point given in metres to a shape in millimetres.
double distance(const TopoDS_Shape &shape, gp_Pnt metres) {
    BRepExtrema_DistShapeShape d(BRepBuilderAPI_MakeVertex(gp_Pnt(metres.XYZ() * 1000.0)).Vertex(),
                                 shape);
    CHECK(d.IsDone());
    return d.Value() / 1000.0;
}

sketch::Sketch circleAt(double z, double radius, QString name = "Section") {
    sketch::Sketch s;
    s.name = name;
    s.frame.origin = {0, 0, z};
    s.circle(s.point({0, 0}), radius);
    return s;
}

QCborMap section(const sketch::Sketch &s) {
    return fields({{"sketch", s.id}, {"mode", "AllClosed"}, {"regions", QCborArray{}}});
}

QCborMap loft(QCborArray sections) {
    return fields({{"version", 1},
                   {"id", newId()},
                   {"kind", "Loft"},
                   {"output", "Solid"},
                   {"operation", "NewBody"},
                   {"target", QCborValue(nullptr)},
                   {"sections", sections},
                   {"centerline", QCborValue(nullptr)},
                   {"guides", QCborArray{}},
                   {"connectors", QCborArray{}},
                   {"start_condition", "None"},
                   {"end_condition", "None"},
                   {"thin", fields({{"mode", "Solid"}})}});
}

TopoDS_Shape only(const model::SupportDefinition &d, const QCborMap &intent) {
    features::ModelingIntent::parse(intent);
    (void)d;
    auto result = evaluateModeling(d, {intent});
    if (result.part.bodies.size() != 1) {
        fprintf(stderr, "bodies %zu\n", result.part.bodies.size());
        for (const auto &b : result.part.bodies) {
            int solids = 0, faces = 0;
            for (TopExp_Explorer e(b.shape, TopAbs_SOLID); e.More(); e.Next())
                ++solids;
            for (TopExp_Explorer e(b.shape, TopAbs_FACE); e.More(); e.Next())
                ++faces;
            fprintf(stderr, " solids %d faces %d vol %g\n", solids, faces, volume(b.shape));
        }
    }
    CHECK(result.part.bodies.size() == 1);
    const auto &shape = result.part.bodies[0].shape;
    CHECK(BRepCheck_Analyzer(shape, true).IsValid());
    return shape;
}

// Unit loft direction dS/dv of the lateral (non-planar) faces where they meet the plane z.
double axialAlignment(const TopoDS_Shape &shape, double zMetres, gp_Dir expected) {
    double worst = 1;
    int sampled = 0;
    for (TopExp_Explorer f(shape, TopAbs_FACE); f.More(); f.Next()) {
        BRepAdaptor_Surface s(TopoDS::Face(f.Current()));
        if (s.GetType() == GeomAbs_Plane)
            continue;
        for (double v : {s.FirstVParameter(), s.LastVParameter()}) {
            for (int i = 0; i < 8; ++i) {
                const double u =
                    s.FirstUParameter() + (s.LastUParameter() - s.FirstUParameter()) * i / 8.0;
                gp_Pnt p;
                gp_Vec du, dv;
                s.D1(u, v, p, du, dv);
                if (std::abs(p.Z() - zMetres * 1000.0) > 1e-6)
                    continue;
                worst = std::min(worst, std::abs(dv.Normalized().Dot(gp_Vec(expected))));
                ++sampled;
            }
        }
    }
    CHECK(sampled >= 8);
    return worst;
}

void loftEndConditions() {
    // Normal-to-section at both ends between coaxial circles: every pole row is the cubic
    // Hermite curve with axial end tangents of the loft length, so r(t) = 20 - 10(3t^2 - 2t^3)
    // mm over z = 100 t mm and V = pi h * integral r^2 dt = pi * 100 * (200 + 100 * 13/35).
    auto a = circleAt(0, 0.020), b = circleAt(0.100, 0.010);
    auto d = base({a, b});
    auto plain = only(d, loft({section(a), section(b)}));
    auto normal = loft({section(a), section(b)});
    normal.insert(QStringLiteral("start_condition"), QStringLiteral("NormalToSection"));
    normal.insert(QStringLiteral("end_condition"), QStringLiteral("NormalToSection"));
    auto shape = only(d, normal);
    const double oracle = pi * 0.100 * (200 + 100 * 13.0 / 35.0) * 1e-6;
    near(volume(shape), oracle, oracle * 1e-6);
    CHECK(std::abs(volume(shape) - volume(plain)) > 1e-7);
    CHECK(axialAlignment(shape, 0, gp::DZ()) > 1 - 1e-9);
    CHECK(axialAlignment(shape, 0.100, gp::DZ()) > 1 - 1e-9);

    // Tangent length scales the Hermite tangent: length 0.5 gives
    // V = pi h * integral (20 - 10 s)^2 dt with z(t) no longer linear, so only compare.
    auto shorter = normal;
    shorter.insert(QStringLiteral("start_length"), 0.5);
    shorter.insert(QStringLiteral("end_length"), 0.5);
    CHECK(std::abs(volume(only(d, shorter)) - oracle) > 1e-8);

    // Direction vector: a datum-free edge direction tilted 45 degrees in XZ.
    sketch::Sketch dir;
    dir.name = "Direction";
    dir.frame.u = {1, 0, 0};
    dir.frame.v = {0, 0, 1};
    auto line = dir.line(dir.point({0, 0}), dir.point({0.010, 0.010}));
    auto dd = base({a, b, dir});
    auto tilted = loft({section(a), section(b)});
    tilted.insert(QStringLiteral("start_condition"), QStringLiteral("DirectionVector"));
    tilted.insert(QStringLiteral("start_direction"),
                  fields({{"reference", ref(dir.id, "Curve", line).map()}, {"reverse", false}}));
    auto tiltedShape = only(dd, tilted);
    CHECK(axialAlignment(tiltedShape, 0, gp_Dir(1, 0, 1)) > 1 - 1e-9);

    // A direction in the section plane cannot leave the section.
    sketch::Sketch flat;
    flat.name = "Flat";
    auto flatLine = flat.line(flat.point({0, 0}), flat.point({0.010, 0}));
    auto df = base({a, b, flat});
    auto inPlane = loft({section(a), section(b)});
    inPlane.insert(QStringLiteral("end_condition"), QStringLiteral("DirectionVector"));
    inPlane.insert(
        QStringLiteral("end_direction"),
        fields({{"reference", ref(flat.id, "Curve", flatLine).map()}, {"reverse", false}}));
    support_fixture::error("InvalidGeometry", [&] { evaluateModeling(df, {inPlane}); });

    // Tangency to adjacent faces stays explicit.
    auto face = loft({section(a), section(b)});
    face.insert(QStringLiteral("start_condition"), QStringLiteral("TangentToFace"));
    support_fixture::error("UnsupportedOperation", [&] { evaluateModeling(d, {face}); });
    puts("loft end conditions verified");
}

QCborMap connector(std::vector<double> parameters) {
    QCborArray points;
    for (size_t i = 0; i < parameters.size(); ++i)
        points.append(fields({{"section", qint64(i)}, {"parameter", parameters[i]}}));
    return fields({{"id", newId()}, {"points", points}});
}

bool hasEdgeBetween(const TopoDS_Shape &shape, gp_Pnt a, gp_Pnt b) {
    for (TopExp_Explorer e(shape, TopAbs_EDGE); e.More(); e.Next()) {
        TopoDS_Vertex v1, v2;
        TopExp::Vertices(TopoDS::Edge(e.Current()), v1, v2);
        auto p1 = BRep_Tool::Pnt(v1), p2 = BRep_Tool::Pnt(v2);
        auto at = [](gp_Pnt p, gp_Pnt q) { return p.Distance(gp_Pnt(q.XYZ() * 1000.0)) < 1e-4; };
        if ((at(p1, a) && at(p2, b)) || (at(p1, b) && at(p2, a)))
            return true;
    }
    return false;
}

void loftConnectors() {
    // A square (four edges) to a triangle (three edges) needs vertex subdivision; two
    // connectors fix two correspondences, and the triangle gains the missing vertex.
    sketch::Sketch square;
    square.name = "Square";
    square.rectangle({-0.020, -0.020}, {0.020, 0.020});
    sketch::Sketch triangle;
    triangle.name = "Triangle";
    triangle.frame.origin = {0, 0, 0.080};
    triangle.polyline({{-0.015, -0.015}, {0.015, -0.015}, {0, 0.015}}, true);
    auto d = base({square, triangle});
    auto plain = loft({section(square), section(triangle)});
    // One connector: formerly refused for unequal edge counts, now equalized.
    auto one = plain;
    one.insert(QStringLiteral("connectors"), QCborArray{connector({0.0, 0.0})});
    CHECK(volume(only(d, one)) > 0);
    auto two = plain;
    two.insert(QStringLiteral("connectors"),
               QCborArray{connector({0.0, 0.0}), connector({0.5, 0.5})});
    auto shape = only(d, two);
    CHECK(volume(shape) > 0);
    // Connector points: perimeter fractions from each wire start, located on the result.
    // The lateral edge between each corresponding pair exists (vertex correspondence).
    TopTools_IndexedMapOfShape unique;
    TopExp::MapShapes(shape, TopAbs_EDGE, unique);
    int connected = 0;
    for (int i = 1; i <= unique.Extent(); ++i) {
        TopoDS_Vertex v1, v2;
        TopExp::Vertices(TopoDS::Edge(unique(i)), v1, v2);
        auto z1 = BRep_Tool::Pnt(v1).Z(), z2 = BRep_Tool::Pnt(v2).Z();
        if (std::abs(z1 - z2) > 79)
            ++connected;
    }
    // Corner (0) of the square meets the first triangle vertex; half the perimeter meets the
    // inserted vertex at half the triangle's perimeter.
    CHECK(hasEdgeBetween(shape, gp_Pnt(-0.020, -0.020, 0), gp_Pnt(-0.015, -0.015, 0.080)));
    // Four lateral edges after equalization (the triangle gains a vertex); each appears once.
    CHECK(connected == 4);

    // Three connectors on circles: allowed, equal-perimeter spans.
    auto c1 = circleAt(0, 0.020), c2 = circleAt(0.060, 0.010);
    auto dc = base({c1, c2});
    auto circles = loft({section(c1), section(c2)});
    circles.insert(QStringLiteral("connectors"),
                   QCborArray{connector({0.0, 0.1}), connector({0.3, 0.4}), connector({0.6, 0.7})});
    auto twisted = only(dc, circles);
    // A twist keeps the frustum ends and changes the walls: area grows, the solid is valid.
    CHECK(volume(twisted) > 0);
    puts("loft connectors verified");
}

void loftHoles() {
    // Annulus r20/r10 to annulus r15/r5 over 100 mm: the difference of two frustums.
    sketch::Sketch a;
    a.name = "AnnulusA";
    a.circle(a.point({0, 0}), 0.020);
    a.circle(a.point({0, 0}), 0.010);
    sketch::Sketch b;
    b.name = "AnnulusB";
    b.frame.origin = {0, 0, 0.100};
    b.circle(b.point({0, 0}), 0.015);
    b.circle(b.point({0, 0}), 0.005);
    auto d = base({a, b});
    auto shape = only(d, loft({section(a), section(b)}));
    auto frustum = [](double r1, double r2) {
        return pi * 0.100 / 3 * (r1 * r1 + r1 * r2 + r2 * r2);
    };
    near(volume(shape), frustum(0.020, 0.015) - frustum(0.010, 0.005), 1e-9);

    // Two separate regions per section, given in opposite orders.
    sketch::Sketch two1;
    two1.name = "Two1";
    two1.circle(two1.point({-0.030, 0}), 0.010);
    two1.circle(two1.point({0.030, 0}), 0.005);
    sketch::Sketch two2;
    two2.name = "Two2";
    two2.frame.origin = {0, 0, 0.100};
    two2.circle(two2.point({0.030, 0}), 0.010);
    two2.circle(two2.point({-0.030, 0}), 0.010);
    auto d2 = base({two1, two2});
    // Disjoint regions publish disjoint bodies.
    auto regions = evaluateModeling(d2, {loft({section(two1), section(two2)})});
    CHECK(regions.part.bodies.size() == 2);
    near(volume(regions.part.bodies[0].shape) + volume(regions.part.bodies[1].shape),
         frustum(0.010, 0.010) + frustum(0.005, 0.010), 1e-9);

    // Unequal hole counts are refused.
    sketch::Sketch solidEnd = circleAt(0.100, 0.015, "SolidEnd");
    auto d3 = base({a, solidEnd});
    support_fixture::error("InvalidGeometry",
                           [&] { evaluateModeling(d3, {loft({section(a), section(solidEnd)})}); });
    puts("loft holes and regions verified");
}

// An arc in the plane y = yMetres through (x0, 0) and (x0, 0.1) bulging to x0 + bulge.
std::pair<sketch::Sketch, QString> bulge(double y, double x0, double bulge) {
    sketch::Sketch s;
    s.name = "Guide";
    s.frame.origin = {0, y, 0};
    s.frame.u = {1, 0, 0};
    s.frame.v = {0, 0, 1};
    // Centre (c, 0.05), radius R: (x0 - c)^2 + 0.05^2 = R^2 and |x0 + bulge - c| = R.
    const double top = x0 + bulge;
    const double c = (top * top - x0 * x0 - 0.0025) / (2 * (top - x0));
    const double r = std::abs(top - c);
    const double half = std::atan2(0.05, std::abs(x0 - c));
    const double start = bulge > 0 ? -half : pi - half;
    auto arc = s.arc(s.point({c, 0.05}), r, start, 2 * half);
    return {s, arc};
}

void loftGuides() {
    sketch::Sketch a;
    a.name = "RectA";
    a.rectangle({-0.020, -0.010}, {0.020, 0.010});
    sketch::Sketch b;
    b.name = "RectB";
    b.frame.origin = {0, 0, 0.100};
    b.rectangle({-0.020, -0.010}, {0.020, 0.010});
    auto [g1, arc1] = bulge(0.010, 0.020, 0.010);
    auto [g2, arc2] = bulge(-0.010, -0.020, -0.010);
    auto d = base({a, b, g1, g2});
    auto plain = only(d, loft({section(a), section(b)}));
    auto guided = loft({section(a), section(b)});
    guided.insert(QStringLiteral("guides"),
                  QCborArray{ref(g1.id, "Curve", arc1).map(), ref(g2.id, "Curve", arc2).map()});
    auto shape = only(d, guided);
    CHECK(volume(shape) > volume(plain) + 1e-7);
    // Both guides lie on the result (sampled along their whole length).
    for (auto [y, x0, sign] : {std::tuple{0.010, 0.020, 1.0}, std::tuple{-0.010, -0.020, -1.0}}) {
        const double top = x0 + sign * 0.010;
        const double c = (top * top - x0 * x0 - 0.0025) / (2 * (top - x0));
        const double r = std::abs(top - c);
        for (int i = 0; i <= 20; ++i) {
            const double z = 0.100 * i / 20.0;
            const double x = c + sign * std::sqrt(r * r - (z - 0.05) * (z - 0.05));
            CHECK(distance(shape, gp_Pnt(x, y, z)) < 1e-8);
        }
    }
    // Both sections lie on the result: corners and edge midpoints.
    for (double z : {0.0, 0.100})
        for (auto [x, y] :
             {std::pair{0.020, 0.0}, std::pair{0.0, 0.010}, std::pair{-0.020, -0.010}})
            CHECK(distance(shape, gp_Pnt(x, y, z)) < 1e-9);

    // A guide that misses a section is refused.
    auto [g3, arc3] = bulge(0.012, 0.020, 0.010);
    auto d3 = base({a, b, g3});
    auto missing = loft({section(a), section(b)});
    missing.insert(QStringLiteral("guides"), QCborArray{ref(g3.id, "Curve", arc3).map()});
    support_fixture::error("InvalidGeometry", [&] { evaluateModeling(d3, {missing}); });

    // Guides with a centerline keep OCCT's single auxiliary spine.
    sketch::Sketch cl;
    cl.name = "Centerline";
    cl.frame.u = {0, 0, 1};
    cl.frame.v = {1, 0, 0};
    auto clLine = cl.line(cl.point({0, 0}), cl.point({0.100, 0}));
    auto dcl = base({a, b, g1, g2, cl});
    auto both = guided;
    both.insert(QStringLiteral("centerline"),
                fields({{"reference", ref(cl.id, "Curve", clLine).map()}, {"reverse", false}}));
    support_fixture::error("UnsupportedOperation", [&] { evaluateModeling(dcl, {both}); });
    puts("loft guides verified");
}

// A line guide in a sketch whose (u, v) axes are given.
std::pair<sketch::Sketch, QString> guideLine(sketch::Vec3 u, sketch::Vec3 v, sketch::Vec2 a,
                                             sketch::Vec2 b) {
    sketch::Sketch s;
    s.name = "SweepGuide";
    s.frame.u = u;
    s.frame.v = v;
    auto line = s.line(s.point(a), s.point(b));
    return {s, line};
}

QCborMap sweep(QString profile, QCborMap path, QCborArray guides) {
    return fields({{"version", 1},
                   {"id", newId()},
                   {"kind", "Sweep"},
                   {"operation", "NewBody"},
                   {"target", QCborValue(nullptr)},
                   {"profile", fields({{"type", "Sketch"},
                                       {"sketch", profile},
                                       {"mode", "AllClosed"},
                                       {"regions", QCborArray{}}})},
                   {"path", fields({{"reference", path}, {"reverse", false}})},
                   {"guides", guides},
                   {"corner_transition", "Round"},
                   {"start_tangency", "None"},
                   {"end_tangency", "None"},
                   {"thin", fields({{"mode", "Solid"}})},
                   {"preview_sections", 0}});
}

void sweepGuides() {
    sketch::Sketch path;
    path.name = "Path";
    path.frame.u = {0, 0, 1};
    path.frame.v = {1, 0, 0};
    auto pathLine = path.line(path.point({0, 0}), path.point({0.100, 0}));
    sketch::Sketch profile;
    profile.name = "Profile";
    profile.rectangle({-0.010, -0.005}, {0.010, 0.005});
    const auto along = ref(path.id, "Curve", pathLine).map();
    const sketch::Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};

    // Two straight guides widen the 20 x 10 mm profile to 40 x 20 mm: scale 1 + t, so
    // V = 200 mm^2 * 100 mm * integral (1 + t)^2 dt = 46666.67 mm^3.
    auto [g1, l1] = guideLine(x, z, {0.010, 0}, {0.020, 0.100});
    auto [g2, l2] = guideLine(x, z, {-0.010, 0}, {-0.020, 0.100});
    auto d = base({path, profile, g1, g2});
    auto two =
        only(d, sweep(profile.id, along,
                      QCborArray{ref(g1.id, "Curve", l1).map(), ref(g2.id, "Curve", l2).map()}));
    near(volume(two), 200e-6 * 0.100 * 7.0 / 3.0, 200e-6 * 0.100 * 1e-5);
    for (int i = 0; i <= 10; ++i) {
        const double t = i / 10.0;
        CHECK(distance(two, gp_Pnt(0.010 * (1 + t), 0, 0.100 * t)) < 1e-6);
        CHECK(distance(two, gp_Pnt(-0.010 * (1 + t), 0, 0.100 * t)) < 1e-6);
    }

    // A third guide on the top edge grows the height by 1 + t/2 only: the affine map
    // diag(1 + t, 1 + t/2) gives V = 20000 mm^3 * (1 + 3/4 + 1/6) = 38333.33 mm^3.
    auto [g3, l3] = guideLine(y, z, {0.005, 0}, {0.0075, 0.100});
    auto d3 = base({path, profile, g1, g2, g3});
    auto three =
        only(d3, sweep(profile.id, along,
                       QCborArray{ref(g1.id, "Curve", l1).map(), ref(g2.id, "Curve", l2).map(),
                                  ref(g3.id, "Curve", l3).map()}));
    near(volume(three), 20000e-9 * (1 + 0.75 + 1.0 / 6.0), 20000e-9 * 1e-5);

    // Curved guides: both arcs lie on the result within 1 um.
    auto [c1, a1] = bulge(0, 0.010, 0.005);
    auto [c2, a2] = bulge(0, -0.010, -0.005);
    auto dc = base({path, profile, c1, c2});
    auto curved =
        only(dc, sweep(profile.id, along,
                       QCborArray{ref(c1.id, "Curve", a1).map(), ref(c2.id, "Curve", a2).map()}));
    CHECK(volume(curved) > 200e-6 * 0.100);
    for (double sign : {1.0, -1.0}) {
        const double x0 = 0.010 * sign, top = x0 + 0.005 * sign;
        const double c = (top * top - x0 * x0 - 0.0025) / (2 * (top - x0));
        const double r = std::abs(top - c);
        for (int i = 0; i <= 20; ++i) {
            const double zz = 0.100 * i / 20.0;
            const double xx = c + sign * std::sqrt(r * r - (zz - 0.05) * (zz - 0.05));
            CHECK(distance(curved, gp_Pnt(xx, 0, zz)) < 1e-6);
        }
    }

    // Four corner guides with one corner moving alone fit no affine map.
    std::vector<sketch::Sketch> sketches{path, profile};
    QCborArray corners;
    for (auto [cx, cy] : {std::pair{0.010, 0.005}, std::pair{-0.010, 0.005},
                          std::pair{-0.010, -0.005}, std::pair{0.010, -0.005}}) {
        sketch::Sketch s;
        s.name = "Corner";
        s.frame.origin = {0, cy, 0};
        s.frame.u = x;
        s.frame.v = z;
        auto moved = cx > 0 && cy > 0 ? 0.015 : cx;
        auto line = s.line(s.point({cx, 0}), s.point({moved, 0.100}));
        corners.append(ref(s.id, "Curve", line).map());
        sketches.push_back(s);
    }
    auto d4 = base(sketches);
    support_fixture::error("UnsupportedOperation",
                           [&] { evaluateModeling(d4, {sweep(profile.id, along, corners)}); });
    puts("sweep guides verified");
}

// Reference to the planar face of `shape` through `point` (metres) with normal `normal`.
QCborMap faceRef(const TopoDS_Shape &shape, QString stage, gp_Pnt point, gp_Dir normal) {
    for (TopExp_Explorer f(shape, TopAbs_FACE); f.More(); f.Next()) {
        BRepAdaptor_Surface s(TopoDS::Face(f.Current()));
        if (s.GetType() == GeomAbs_Plane && s.Plane().Axis().Direction().IsParallel(normal, 1e-9) &&
            s.Plane().Distance(gp_Pnt(point.XYZ() * 1000.0)) < 1e-6) {
            auto r = ref(stage, "Face");
            r.topology = supportToken(f.Current());
            return r.map();
        }
    }
    throw std::runtime_error("face not found");
}

QCborMap fillet(QString stage, QString method, QString bodyId = {}) {
    return fields({{"version", 1},
                   {"id", newId()},
                   {"kind", "Fillet"},
                   {"target", body(stage, bodyId)},
                   {"method", method},
                   {"propagate_tangent", true}});
}

// Plate 80 x 60 x 10 mm and a rib along x of trapezoid cross-section (bottom b, top w, height
// h) drawn on the x = 0 plane and extruded 80 mm, so its ends are square to its edges.
struct Rib {
    model::SupportDefinition definition;
    QCborArray intents;
    QString stage, body;
    TopoDS_Shape shape;
};

Rib rib(double b, double w, double h) {
    sketch::Sketch plate;
    plate.name = "Plate";
    plate.frame.origin = {0, 0, -0.010};
    plate.rectangle({0, -0.030}, {0.080, 0.030});
    sketch::Sketch section;
    section.name = "RibSection";
    section.frame.u = {0, 1, 0};
    section.frame.v = {0, 0, 1};
    section.polyline({{-b / 2, -0.001}, {b / 2, -0.001}, {w / 2, h}, {-w / 2, h}}, true);
    Rib result;
    result.definition = base({plate, section});
    auto first = extrude(plate.id);
    first.insert(QStringLiteral("direction1"), blind(0.010));
    auto stage = first.value("id").toString();
    auto second = extrude(section.id, "Add", body(stage));
    second.insert(QStringLiteral("direction1"), blind(0.080));
    result.intents = {first, second};
    result.stage = second.value("id").toString();
    result.body = stage;
    auto evaluated = evaluateModeling(result.definition, result.intents);
    CHECK(evaluated.part.bodies.size() == 1);
    result.shape = evaluated.part.bodies[0].shape;
    return result;
}

double cornerArea(double phi, double r) {
    return r * r * (1 / std::tan(phi / 2) - (pi - phi) / 2);
}

void fullRound() {
    // Parallel rib 10 mm wide, 20 mm above the plate: R = 5 mm and the round removes
    // 2 * 80 * 25 * (1 - pi/4) mm^3.
    for (auto [b, label] : {std::pair{0.010, "parallel"}, std::pair{0.0135, "drafted"}}) {
        const double w = 0.010, h = 0.020;
        auto r = rib(b, w, h);
        const double draft = std::atan((b - w) / 2 / (h + 0.001));
        const gp_Pnt topLeft(0.040, -w / 2, h), topRight(0.040, w / 2, h);
        auto intent = fillet(r.stage, "FullRound", r.body);
        intent.insert(QStringLiteral("side_faces1"),
                      QCborArray{faceRef(r.shape, r.stage, topLeft,
                                         gp_Dir(0, -std::cos(draft), std::sin(draft)))});
        intent.insert(QStringLiteral("center_faces"),
                      QCborArray{faceRef(r.shape, r.stage, topLeft, gp::DZ())});
        intent.insert(QStringLiteral("side_faces2"),
                      QCborArray{faceRef(r.shape, r.stage, topRight,
                                         gp_Dir(0, std::cos(draft), std::sin(draft)))});
        features::ModelingIntent::parse(intent);
        auto intents = r.intents;
        intents.append(intent);
        auto result = evaluateModeling(r.definition, intents);
        const auto &shape = result.part.bodies[0].shape;
        CHECK(BRepCheck_Analyzer(shape, true).IsValid());
        const double phi = pi / 2 + draft;
        const double radius = w / 2 * std::tan(phi / 2);
        const double expected = volume(r.shape) - 2 * 0.080 * cornerArea(phi, radius);
        near(volume(shape), expected, 1e-12);
        // The center face is consumed; the round touches the rib's mid-plane at the top.
        bool top = false;
        for (TopExp_Explorer f(shape, TopAbs_FACE); f.More(); f.Next()) {
            BRepAdaptor_Surface s(TopoDS::Face(f.Current()));
            top = top || (s.GetType() == GeomAbs_Plane &&
                          s.Plane().Axis().Direction().IsParallel(gp::DZ(), 1e-9) &&
                          std::abs(s.Plane().Location().Z() - h * 1000) < 1e-6);
        }
        CHECK(!top);
        CHECK(distance(shape, gp_Pnt(0.040, 0, h)) < 1e-9);
        std::printf("full round %s: R = %.6f mm\n", label, radius * 1000);
    }

    // A rib extruded with drafted ends: the corner material would survive at the ends.
    sketch::Sketch plate;
    plate.name = "Plate";
    plate.rectangle({0, 0}, {0.080, 0.060});
    sketch::Sketch ribPlan;
    ribPlan.name = "RibPlan";
    ribPlan.frame.origin = {0, 0, 0.010};
    ribPlan.rectangle({0.010, 0.025}, {0.070, 0.035});
    auto d = base({plate, ribPlan});
    auto p = extrude(plate.id);
    auto stage = p.value("id").toString();
    auto drafted = extrude(ribPlan.id, "Add", body(stage));
    drafted.insert(QStringLiteral("direction1"), blind(0.020, 5 * pi / 180));
    auto evaluated = evaluateModeling(d, {p, drafted});
    const auto &shape = evaluated.part.bodies[0].shape;
    const auto ribStage = drafted.value("id").toString();
    QCborMap side1, center, side2;
    for (TopExp_Explorer f(shape, TopAbs_FACE); f.More(); f.Next()) {
        BRepAdaptor_Surface s(TopoDS::Face(f.Current()));
        if (s.GetType() != GeomAbs_Plane)
            continue;
        auto n = s.Plane().Axis().Direction();
        auto r = ref(ribStage, "Face");
        r.topology = supportToken(f.Current());
        if (n.IsParallel(gp::DZ(), 1e-9) && s.Plane().Location().Z() > 29)
            center = r.map();
        else if (std::abs(n.X()) < 1e-9 && std::abs(n.Y()) > 0.9 && s.Plane().Location().Z() >= 0)
            (gp_Vec(n).Dot(gp_Vec(0, 1, 0)) *
                         (f.Current().Orientation() == TopAbs_REVERSED ? -1 : 1) <
                     0
                 ? side1
                 : side2) = r.map();
    }
    auto endless = fillet(ribStage, "FullRound", stage);
    endless.insert(QStringLiteral("side_faces1"), QCborArray{side1});
    endless.insert(QStringLiteral("center_faces"), QCborArray{center});
    endless.insert(QStringLiteral("side_faces2"), QCborArray{side2});
    support_fixture::error("UnsupportedOperation",
                           [&] { evaluateModeling(d, {p, drafted, endless}); });
    puts("full round verified");
}

void faceFillet() {
    // Top and side faces of a 40 x 30 x 20 mm block share one edge: the face fillet is the
    // edge fillet of that edge, removing 40 * 16 * (1 - pi/4) mm^3 at r = 4 mm.
    sketch::Sketch block;
    block.rectangle({0, 0}, {0.040, 0.030});
    auto d = base({block});
    auto e = extrude(block.id);
    e.insert(QStringLiteral("direction1"), blind(0.020));
    auto stage = e.value("id").toString();
    auto shape = evaluateModeling(d, {e}).part.bodies[0].shape;
    auto intent = fillet(stage, "Face");
    intent.insert(QStringLiteral("radius"), 0.004);
    intent.insert(QStringLiteral("faces1"),
                  QCborArray{faceRef(shape, stage, gp_Pnt(0, 0, 0.020), gp::DZ())});
    intent.insert(QStringLiteral("faces2"),
                  QCborArray{faceRef(shape, stage, gp_Pnt(0, 0, 0), gp::DY())});
    features::ModelingIntent::parse(intent);
    auto filleted = evaluateModeling(d, {e, intent}).part.bodies[0].shape;
    near(volume(filleted), (40.0 * 30 * 20 - 40 * 16 * (1 - pi / 4)) * 1e-9, 1e-12);

    // Top and bottom share no edge: refused with the R1 reason.
    auto gap = fillet(stage, "Face");
    gap.insert(QStringLiteral("radius"), 0.004);
    gap.insert(QStringLiteral("faces1"),
               QCborArray{faceRef(shape, stage, gp_Pnt(0, 0, 0.020), gp::DZ())});
    gap.insert(QStringLiteral("faces2"),
               QCborArray{faceRef(shape, stage, gp_Pnt(0, 0, 0), gp::DZ())});
    support_fixture::error("UnsupportedOperation", [&] { evaluateModeling(d, {e, gap}); });
    puts("face fillet verified");
}

void patternSkip() {
    // T7 Tutorial 1 hole pattern: a 10 mm through hole patterned 4 x 2 at 43 and 40 mm on a
    // 200 x 200 x 20 mm plate. Skipping instances removes exactly their holes; resuming one
    // restores it.
    sketch::Sketch plate;
    auto lines = plate.rectangle({0, 0}, {0.200, 0.200});
    sketch::Sketch points;
    points.name = "HolePositions";
    auto point = points.point({0.020, 0.020});
    auto d = base({plate, points});
    auto e = extrude(plate.id);
    e.insert(QStringLiteral("direction1"), blind(0.020));
    auto stage = e.value("id").toString();
    auto shape = evaluateModeling(d, {e}).part.bodies[0].shape;
    auto hole = fields(
        {{"version", 1},
         {"id", newId()},
         {"kind", "Hole"},
         {"operation", "Cut"},
         {"target", body(stage)},
         {"family", "Simple"},
         {"placement", fields({{"face", faceRef(shape, stage, gp_Pnt(0.1, 0.1, 0.020), gp::DZ())},
                               {"sketch", points.id},
                               {"points", QCborArray{point}}})},
         {"sizing", fields({{"mode", "Custom"}, {"diameter", 0.010}, {"depth", 0.020}})},
         {"termination", fields({{"mode", "ThroughAll"}, {"depth_reference", "Shoulder"}})}});
    auto seed = hole.value("id").toString();
    auto direction = [&](int line, double spacing, int count) {
        return fields({{"reference", ref(plate.id, "Curve", lines[line]).map()},
                       {"spacing", spacing},
                       {"count", count},
                       {"reverse", false}});
    };
    auto linear = fields({{"version", 1},
                          {"id", newId()},
                          {"kind", "LinearPattern"},
                          {"operation", "Cut"},
                          {"target", body(seed, stage)},
                          {"seed_kind", "Feature"},
                          {"seed", seed},
                          {"direction1", direction(0, 0.043, 4)},
                          {"direction2", direction(1, 0.040, 2)}});
    const double single = pi * 0.005 * 0.005 * 0.020, plateVolume = 0.200 * 0.200 * 0.020;
    auto holes = [&](const QCborMap &pattern) {
        features::ModelingIntent::parse(pattern);
        auto result = evaluateModeling(d, {e, hole, pattern});
        return (plateVolume - volume(result.part.bodies[0].shape)) / single;
    };
    near(holes(linear), 8, 1e-6);
    auto skipped = linear;
    skipped.insert(QStringLiteral("skip"), QCborArray{"1/0", "3/1"});
    near(holes(skipped), 6, 1e-6);
    {
        // The skipped positions are solid; a kept one is a hole.
        auto result = evaluateModeling(d, {e, hole, skipped}).part.bodies[0].shape;
        CHECK(distance(result, gp_Pnt(0.020 + 0.043, 0.020, 0.010)) > 0.004);
        CHECK(distance(result, gp_Pnt(0.020 + 3 * 0.043, 0.020 + 0.040, 0.010)) > 0.004);
        CHECK(distance(result, gp_Pnt(0.020 + 2 * 0.043, 0.020, 0.010)) < 0.0051);
        // Every face of a kept instance names its instance (the viewport picks a face to skip
        // its instance); the seed and the skipped instances name none.
        auto topology = evaluateModeling(d, {e, hole, skipped}).part.topology();
        QSet<QString> named;
        int holeFaces = 0;
        for (auto value : topology) {
            auto m = value.toMap();
            if (!m.contains(QStringLiteral("instance")))
                continue;
            CHECK(m.value("pattern") == linear.value("id"));
            CHECK(m.value("token").toString().startsWith("face/"));
            auto instance = m.value("instance").toString();
            named.insert(instance);
            auto c = m.value("center_si").toArray();
            auto parts = instance.split('/');
            double x = 0.020 + parts[0].toInt() * 0.043, y = 0.020 + parts[1].toInt() * 0.040;
            if (std::hypot(c[0].toDouble() - x, c[1].toDouble() - y) < 1e-9 &&
                std::abs(c[2].toDouble() - 0.010) < 1e-9)
                ++holeFaces;
        }
        CHECK((named == QSet<QString>{"1/1", "2/0", "2/1", "3/0", "0/1"}));
        CHECK(holeFaces == 5);
    }
    auto resumed = linear;
    resumed.insert(QStringLiteral("skip"), QCborArray{"1/0"});
    near(holes(resumed), 7, 1e-6);

    // Circular: six holes at 60 degrees about a vertical axis 42.4 mm from the seed (all
    // inside the plate), two skipped.
    sketch::Sketch axis;
    axis.name = "Axis";
    axis.frame.origin = {0.050, 0.050, 0};
    axis.frame.u = {0, 0, 1};
    axis.frame.v = {1, 0, 0};
    auto axisLine = axis.line(axis.point({0, 0}), axis.point({0.020, 0}));
    auto dc = base({plate, points, axis});
    auto circular = fields({{"version", 1},
                            {"id", newId()},
                            {"kind", "CircularPattern"},
                            {"operation", "Cut"},
                            {"target", body(seed, stage)},
                            {"seed_kind", "Feature"},
                            {"seed", seed},
                            {"axis", ref(axis.id, "Curve", axisLine).map()},
                            {"count", 6},
                            {"equal_spacing", true},
                            {"angle", 2 * pi},
                            {"reverse", false},
                            {"skip", QCborArray{"2/0", "4/0"}}});
    features::ModelingIntent::parse(circular);
    auto ring = evaluateModeling(dc, {e, hole, circular}).part.bodies[0].shape;
    near((plateVolume - volume(ring)) / single, 4, 1e-6);

    // Contract: no seed, no out-of-range or malformed index, at least one instance left.
    for (QCborArray bad : {QCborArray{"0/0"}, QCborArray{"4/0"}, QCborArray{"1/2"},
                           QCborArray{"01/0"}, QCborArray{"1/0", "1/0"}, QCborArray{},
                           QCborArray{"1/0", "2/0", "3/0", "0/1", "1/1", "2/1", "3/1"}}) {
        auto invalid = linear;
        invalid.insert(QStringLiteral("skip"), bad);
        support_fixture::error("InvalidInput", [&] { features::ModelingIntent::parse(invalid); });
    }
    puts("pattern instances to skip verified");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        loftEndConditions();
        loftConnectors();
        loftHoles();
        loftGuides();
        sweepGuides();
        fullRound();
        faceFillet();
        patternSkip();
        puts("PASS: cm8 cm6 restrictions");
        return 0;
    } catch (const std::exception &e) {
        fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
