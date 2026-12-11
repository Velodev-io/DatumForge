// CM1 conic conversions and spline and ellipse operands of projected edges. A version 4
// conversion keeps a circle in a non-parallel plane, and an ellipse, elliptical: an Ellipse
// or EllipticalArc with a Fixed centre and focus and generated MinorRadius (and StartAngle
// and Sweep) dimensions. Through the project store, drawn geometry is then related to a
// projected ellipse edge, a projected spline edge and its control points, and a projected
// straight edge: a line Tangent to the ellipse, a drawn ellipse and a drawn spline tangent
// to the straight edge, a line tangent to the spline, and points Horizontal and Vertical
// to the spline's control points.
#include "SupportFixture.hpp"
#include "geometry/occt/Convert.hpp"
#include "model/SupportEditing.hpp"
#include "persistence/Database.hpp"
#include "persistence/ProjectStore.hpp"
#include "sketch/Curves.hpp"
#include "sketch/Solver.hpp"
#include <BRepAdaptor_Curve.hxx>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUuid>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <cmath>
#include <numbers>
using namespace cad;
using namespace support_fixture;
using sketch::fields;
namespace {
constexpr double pi = std::numbers::pi;
QString derived(QString member, QString role) {
    return QUuid::createUuidV5(QUuid(member), role.toUtf8()).toString(QUuid::WithoutBraces);
}
const sketch::Entity &only(const sketch::Sketch &s, QString kind) {
    const sketch::Entity *found = nullptr;
    for (auto &e : s.entities)
        if (e.kind == kind) {
            CHECK(!found);
            found = &e;
        }
    CHECK(found);
    return *found;
}
const sketch::Constraint &dimension(const sketch::Sketch &s, QString member, QString kind) {
    auto it = std::find_if(s.constraints.begin(), s.constraints.end(),
                           [&](auto &c) { return c.a == member && c.kind == kind; });
    CHECK(it != s.constraints.end());
    CHECK(it->id == derived(member, kind.toLower()) && it->driving && it->b.isEmpty());
    return *it;
}
void point(sketch::Vec2 actual, double x, double y, double tolerance = 1e-12) {
    near(actual.x, x, tolerance);
    near(actual.y, y, tolerance);
}
sketch::Vec2 flat(sketch::Vec3 p) {
    return {p[0], p[1]};
}
// How far `p` is from the ellipse: the ellipse's implicit value minus one.
double offEllipse(const sketch::Sketch &s, const sketch::Entity &e, sketch::Vec2 p) {
    auto c = s.entity(e.a).point, f = s.entity(e.b).point;
    double fx = f.x - c.x, fy = f.y - c.y, d = std::hypot(fx, fy);
    double ax = fx / d, ay = fy / d, major = std::hypot(d, e.radius);
    double x = (p.x - c.x) * ax + (p.y - c.y) * ay, y = -(p.x - c.x) * ay + (p.y - c.y) * ax;
    return x * x / (major * major) + y * y / (e.radius * e.radius) - 1;
}
double majorOf(const sketch::Sketch &s, const sketch::Entity &e) {
    return std::hypot(sketch::length(s.entity(e.a).point, s.entity(e.b).point), e.radius);
}
model::Conversion conic(QString target, domain::GeometryReference source) {
    model::Conversion c;
    c.sketch = target;
    c.sources = {source};
    c.slotIdentity = true;
    c.analytic = true;
    c.conics = true;
    return c;
}

void serialization() {
    auto c = conic(newId(), ref(newId(), "Curve", newId()));
    auto map = c.map();
    CHECK(map.value("version") == 4 && map.value("curves") == "Conic");
    CHECK(model::Conversion::parse(map).map() == map);
    auto parsed = model::Conversion::parse(map);
    CHECK(parsed.analytic && parsed.conics);
    auto wrong = map;
    wrong.insert(QStringLiteral("curves"), "Analytic");
    error("InvalidInput", [&] { model::Conversion::parse(wrong); });
    auto older = map;
    older.insert(QStringLiteral("version"), 3);
    error("InvalidInput", [&] { model::Conversion::parse(older); });
    c.analytic = false;
    error("InvalidInput", [&] { c.map(); });
}

// A 10 mm circle in a plane tilted 60° projects to a 10 × 5 mm ellipse.
void tiltedCircle() {
    geometry::SupportReferences scene;
    sketch::Sketch source, target;
    source.frame.v = {0, .5, std::sqrt(.75)};
    auto circle = source.circle(source.point({.005, .006}), .01);
    scene.sketches[source.id] = source;
    auto c = conic(target.id, ref(source.id, "Curve", circle));
    auto out = geometry::convert(c, target.frame, scene);
    CHECK(out.entities.size() == 3 && out.constraints.size() == 3);
    auto &e = only(out, "Ellipse");
    CHECK(e.id == derived(c.id, "curve/slot/0"));
    CHECK(e.a == derived(c.id, "slot/0/center") && e.b == derived(c.id, "slot/0/focus"));
    point(out.entity(e.a).point, .005, .003);
    point(out.entity(e.b).point, .005 + std::sqrt(.01 * .01 - .005 * .005), .003);
    near(e.radius, .005);
    near(dimension(out, e.id, "MinorRadius").value, .005);
    for (auto member : {e.a, e.b}) {
        auto &fixed = dimension(out, member, "Fixed");
        point({fixed.value, fixed.second}, out.entity(member).point.x, out.entity(member).point.y);
    }
    for (int i = 0; i < 24; ++i) {
        auto t = 2 * pi * i / 24;
        auto p = flat(source.frame.world({.005 + .01 * std::cos(t), .006 + .01 * std::sin(t)}));
        near(offEllipse(out, e, p), 0, 1e-12);
    }
    out.validate();
    CHECK(geometry::convert(c, target.frame, scene).map() == out.map());

    // Version 3 keeps it a spline; edge-on it collapses, as before.
    c.conics = false;
    CHECK(only(geometry::convert(c, target.frame, scene), "Spline").kind == "Spline");
    c.conics = true;
    source.frame.v = {0, 0, 1};
    scene.sketches[source.id] = source;
    error("InvalidGeometry", [&] { geometry::convert(c, target.frame, scene); });
}

// An ellipse turned 30° in a parallel plane, converted with a quarter turn and scale 1.5.
void parallelEllipse() {
    geometry::SupportReferences scene;
    sketch::Sketch source, target;
    source.frame.origin = {.002, .001, .03};
    source.frame.u = {std::cos(pi / 6), std::sin(pi / 6), 0};
    source.frame.v = {-std::sin(pi / 6), std::cos(pi / 6), 0};
    auto ellipse = sketch::createEllipse(source, {.01, 0}, {.03, 0}, {.01, .008});
    scene.sketches[source.id] = source;
    auto c = conic(target.id, ref(source.id, "Curve", ellipse));
    c.angle = pi / 2;
    c.scale = 1.5;
    auto out = geometry::convert(c, target.frame, scene);
    auto &e = only(out, "Ellipse");
    near(e.radius, .012);
    near(majorOf(out, e), .03);
    auto transform = [&](sketch::Vec2 p) { return sketch::Vec2{-1.5 * p.y, 1.5 * p.x}; };
    for (int i = 0; i < 24; ++i) {
        auto p = sketch::curveValue(source, source.entity(ellipse), 2 * pi * i / 24);
        near(offEllipse(out, e, transform(flat(source.frame.world(p)))), 0, 1e-12);
    }
    auto centre = transform(flat(source.frame.world({.01, 0})));
    point(out.entity(e.a).point, centre.x, centre.y);
    out.validate();
}

// Elliptical arcs: an ellipse arc facing and facing away, and an arc of a tilted circle. The
// converted arc has the source's end points, its middle and its sweep.
void ellipticalArcs() {
    for (int variant = 0; variant < 3; ++variant) {
        geometry::SupportReferences scene;
        sketch::Sketch source, target;
        source.frame.origin = {.003, -.004, .02};
        if (variant == 1)
            source.frame.v = {0, -1, 0};
        if (variant == 2)
            source.frame.v = {0, .6, .8};
        auto arc = variant == 2 ? source.arc(source.point({.01, .02}), .01, .3, 1.2)
                                : sketch::createEllipse(source, {.01, .02}, {.03, .02}, {.01, .03},
                                                        true, .3, 1.2);
        scene.sketches[source.id] = source;
        auto c = conic(target.id, ref(source.id, "Curve", arc));
        auto out = geometry::convert(c, target.frame, scene);
        auto &e = only(out, "EllipticalArc");
        CHECK(out.constraints.size() == 5);
        near(e.sweep, 1.2, 1e-12);
        near(dimension(out, e.id, "StartAngle").value, e.start);
        near(dimension(out, e.id, "Sweep").value, e.sweep);
        near(dimension(out, e.id, "MinorRadius").value, e.radius);
        auto &a = source.entity(arc);
        auto source0 = flat(source.frame.world(sketch::curveValue(source, a, .3))),
             source1 = flat(source.frame.world(sketch::curveValue(source, a, 1.5))),
             middle = flat(source.frame.world(sketch::curveValue(source, a, .9)));
        auto p = sketch::curveValue(out, e, e.start),
             q = sketch::curveValue(out, e, e.start + e.sweep);
        if (sketch::length(p, source0) > sketch::length(p, source1))
            std::swap(p, q);
        point(p, source0.x, source0.y);
        point(q, source1.x, source1.y);
        auto m = sketch::curveValue(out, e, e.start + e.sweep / 2);
        point(m, middle.x, middle.y);
        out.validate();
    }
}

struct Body {
    sketch::Sketch base;
    features::Feature extrude;
};
Body extruded(sketch::Sketch base) {
    Body b;
    b.base = std::move(base);
    b.extrude.parameters = fields({{"sketch", b.base.id},
                                   {"operation", "NewBody"},
                                   {"target", ""},
                                   {"depth", .01},
                                   {"extent", "Forward"}});
    return b;
}
// An elliptical boss: centre (30, 20) mm, 20 × 10 mm semi-axes along X and Y.
Body boss(QString sketchId, double minor) {
    sketch::Sketch s;
    s.id = sketchId;
    sketch::createEllipse(s, {.03, .02}, {.05, .02}, {.03, .02 + minor});
    return extruded(s);
}
// A plate bounded by a cubic spline over a 40 mm straight edge on Y = 0, X = 60 to 100 mm.
Body hump(QString sketchId) {
    sketch::Sketch s;
    s.id = sketchId;
    auto curve = sketch::createSpline(s, {{.06, 0}, {.07, .03}, {.09, .03}, {.10, 0}});
    auto poles = s.entity(curve).poles;
    s.line(poles.back(), poles.front());
    return extruded(s);
}
TopoDS_Shape stage(const Body &b) {
    auto part = kernel::Part::build(sketch::encode({b.base}), features::encode({b.extrude}));
    return part.stages.value(b.extrude.id);
}
QString topEdge(const TopoDS_Shape &body, GeomAbs_CurveType type) {
    QString found;
    TopTools_IndexedMapOfShape edges;
    TopExp::MapShapes(body, TopAbs_EDGE, edges);
    for (int i = 1; i <= edges.Extent(); ++i) {
        BRepAdaptor_Curve curve(TopoDS::Edge(edges(i)));
        double mid = (curve.FirstParameter() + curve.LastParameter()) / 2;
        if (curve.GetType() != type ||
            std::abs(curve.Value(curve.FirstParameter()).Z() - 10) > 1e-9 ||
            std::abs(curve.Value(mid).Z() - 10) > 1e-9)
            continue;
        CHECK(found.isEmpty());
        found = geometry::supportToken(edges(i));
    }
    CHECK(!found.isEmpty());
    return found;
}
const sketch::Sketch &find(const std::vector<sketch::Sketch> &all, QString id) {
    auto it = std::find_if(all.begin(), all.end(), [&](auto &s) { return s.id == id; });
    CHECK(it != all.end());
    return *it;
}
sketch::Constraint relation(QString kind, QString a, QString b = {}, double value = 0,
                            double second = 0) {
    sketch::Constraint c;
    c.kind = kind;
    c.a = a;
    c.b = b;
    c.value = value;
    c.second = second;
    return c;
}
// The solved CurveTangent: the same point on both curves and parallel derivatives.
void touching(const sketch::Sketch &s, QString id) {
    auto &c = *std::find_if(s.constraints.begin(), s.constraints.end(),
                            [&](auto &k) { return k.id == id; });
    auto &a = s.entity(c.a), &b = s.entity(c.b);
    auto p = sketch::curveValue(s, a, c.value), q = sketch::curveValue(s, b, c.second);
    point(p, q.x, q.y, 1e-9);
    auto u = sketch::curveDerivative(s, a, c.value), v = sketch::curveDerivative(s, b, c.second);
    near((u.x * v.y - u.y * v.x) / (std::hypot(u.x, u.y) * std::hypot(v.x, v.y)), 0, 1e-8);
}
// A line touches an ellipse when, in the ellipse's frame scaled to a unit circle, it is at
// distance one from the centre.
void lineTouches(const sketch::Sketch &s, const sketch::Entity &line, const sketch::Entity &e) {
    auto c = s.entity(e.a).point, f = s.entity(e.b).point;
    double d = sketch::length(c, f), ax = (f.x - c.x) / d, ay = (f.y - c.y) / d,
           major = std::hypot(d, e.radius);
    auto local = [&](sketch::Vec2 p) {
        double x = (p.x - c.x) * ax + (p.y - c.y) * ay, y = -(p.x - c.x) * ay + (p.y - c.y) * ax;
        return sketch::Vec2{x / major, y / e.radius};
    };
    auto p = local(s.entity(line.a).point), q = local(s.entity(line.b).point);
    near(std::abs(p.x * q.y - p.y * q.x) / sketch::length(p, q), 1, 1e-9);
}

void fix(sketch::Sketch &s, QString id) {
    sketch::Constraint f;
    f.kind = "Fixed";
    f.a = id;
    f.value = s.entity(id).point.x;
    f.second = s.entity(id).point.y;
    s.constraints.push_back(f);
}
// Solves one CurveTangent in a plain sketch and checks the contact.
void solvesTangent(sketch::Sketch s, QString a, QString b, double u, double v) {
    sketch::Constraint c;
    c.kind = "CurveTangent";
    c.a = a;
    c.b = b;
    c.value = u;
    c.second = v;
    auto du = sketch::curveDerivative(s, s.entity(a), u),
         dv = sketch::curveDerivative(s, s.entity(b), v);
    c.reversed = du.x * dv.x + du.y * dv.y < 0;
    s.constraints.push_back(c);
    auto out = sketch::evaluate(sketch::encode({s}), sketch::encode({s}), true);
    auto solved = sketch::parse(out.value("sketches").toArray())[0];
    touching(solved, c.id);
}
// A spline is tangent to fixed geometry by moving its own control points: the solver's
// spline (sketch/CurveConstraint.hpp) has derivatives. With the pinned spline it was not.
void splineTangency() {
    auto wave = [](sketch::Sketch &s, double sign) {
        return sketch::createSpline(s, {{.062, -.004 * sign},
                                        {.065, -.0005 * sign},
                                        {.069, -.0005 * sign},
                                        {.072, -.004 * sign}});
    };
    {
        sketch::Sketch s;
        auto a = s.point({.06, 0}), b = s.point({.10, 0});
        auto line = s.line(a, b);
        fix(s, a);
        fix(s, b);
        auto w = wave(s, 1);
        solvesTangent(s, line, w, .175, .5);
        solvesTangent(s, w, line, .5, .175);
        // A fixed line and an ellipse.
        auto e = sketch::createEllipse(s, {.08, -.006}, {.088, -.006}, {.08, -.001});
        solvesTangent(s, e, line, pi / 2, .5);
    }
    {
        // A held spline and a free line from a point beside it.
        sketch::Sketch s;
        auto w = sketch::createSpline(s, {{.06, 0}, {.07, .03}, {.09, .03}, {.10, 0}});
        for (auto pole : s.entity(w).poles)
            fix(s, pole);
        auto line = s.line(s.point({.0955, .0105}), s.point({.105, .021}));
        solvesTangent(s, line, w, 0, .87);
    }
    {
        // A fixed circle and a spline above it.
        sketch::Sketch s;
        auto centre = s.point({.067, -.02});
        auto circle = s.circle(centre, .019);
        fix(s, centre);
        s.constraints.push_back(relation("Radius", circle, {}, .019));
        auto w = wave(s, -1);
        solvesTangent(s, w, circle, .5, pi / 2);
    }
}

void modelEdges(const QString &rootPath, const QString &filesPath) {
    storage::ProjectStore store(rootPath);
    auto project = newId(), doc = newId();
    store.create(project);
    auto command = [&](QString name, QCborMap payload = {}) {
        wire::Envelope e;
        e.command = name;
        e.payload = payload;
        e.context.project = project;
        e.context.document = doc;
        e.revision = store.revision();
        return e;
    };
    auto setModel = [&](const model::SupportDefinition &m) {
        store.execute(command("SetModelSupports", fields({{"model", m.map()}})));
    };
    auto supports = [&] {
        return model::SupportDefinition::parse(store.featureState(doc).value("supports").toMap());
    };
    auto accepted = [&] { return sketch::parse(store.sketches(doc)); };
    store.execute(command("CreateDocument", fields({{"id", doc},
                                                    {"properties_entity", newId()},
                                                    {"name", "Conic conversion"},
                                                    {"type", "Part"},
                                                    {"units", "mm"}})));
    auto ellipseBody = boss(newId(), .01), splineBody = hump(newId());
    auto ellipseEdge = ref(ellipseBody.extrude.id, "Edge"),
         splineEdge = ref(splineBody.extrude.id, "Edge"),
         straightEdge = ref(splineBody.extrude.id, "Edge");
    ellipseEdge.topology = topEdge(stage(ellipseBody), GeomAbs_Ellipse);
    splineEdge.topology = topEdge(stage(splineBody), GeomAbs_BSplineCurve);
    straightEdge.topology = topEdge(stage(splineBody), GeomAbs_Line);

    // A sketch 10 mm above the tops, with the three edges converted into it.
    sketch::Sketch target;
    target.frame.origin = {0, 0, .02};
    auto conversion = conic(target.id, ellipseEdge);
    conversion.sources = {ellipseEdge, splineEdge, straightEdge};
    model::SupportDefinition definition;
    definition.document = doc;
    definition.sketches = sketch::encode({ellipseBody.base, splineBody.base, target});
    definition.features = features::encode({ellipseBody.extrude, splineBody.extrude});
    definition.conversions = {conversion};
    definition.history = {ellipseBody.base.id,   ellipseBody.extrude.id, splineBody.base.id,
                          splineBody.extrude.id, conversion.id,          target.id};
    setModel(definition);
    auto converted = find(accepted(), target.id);
    auto ellipse = only(converted, "Ellipse").id, spline = only(converted, "Spline").id,
         edge = only(converted, "Line").id;
    auto splineEntity = converted.entity(spline);
    CHECK(splineEntity.poles.size() == 4);
    // The edge may run either way: find the control points at (70, 30) and (90, 30) mm.
    QString left, right;
    for (auto &pole : splineEntity.poles) {
        auto q = converted.entity(pole).point;
        if (sketch::length(q, {.07, .03}) < 1e-9)
            left = pole;
        if (sketch::length(q, {.09, .03}) < 1e-9)
            right = pole;
    }
    CHECK(!left.isEmpty() && !right.isEmpty());
    auto checkEllipse = [&](const sketch::Sketch &s, double minor) {
        auto &e = s.entity(ellipse);
        point(s.entity(e.a).point, .03, .02, 1e-9);
        near(majorOf(s, e), .02, 1e-12);
        near(e.radius, minor, 1e-12);
        near(dimension(s, ellipse, "MinorRadius").value, minor, 1e-12);
    };
    checkEllipse(converted, .01);

    // Drawn geometry related to the projections.
    auto drawn = accepted();
    auto &s = const_cast<sketch::Sketch &>(find(drawn, target.id));
    // A horizontal line on the ellipse's top.
    auto cap = s.line(s.point({.02, .0305}), s.point({.04, .0302}));
    // A drawn ellipse and a drawn spline under the straight edge, tangent to it.
    auto lineAt = [&](double x) {
        auto &l = s.entity(edge);
        auto a = s.entity(l.a).point, b = s.entity(l.b).point;
        return (x - a.x) / (b.x - a.x);
    };
    auto pebble = sketch::createEllipse(s, {.08, -.006}, {.088, -.006}, {.08, -.001});
    auto wave =
        sketch::createSpline(s, {{.062, -.004}, {.065, -.0005}, {.069, -.0005}, {.072, -.004}});
    // A line tangent to the projected spline near (97, 8) mm, starting at the contact.
    double rayAt = splineEntity.start;
    for (int i = 0; i <= 200; ++i) {
        double u = splineEntity.start + splineEntity.sweep * i / 200;
        if (sketch::length(sketch::curveValue(s, s.entity(spline), u), {.097, .008}) <
            sketch::length(sketch::curveValue(s, s.entity(spline), rayAt), {.097, .008}))
            rayAt = u;
    }
    auto contact = sketch::curveValue(s, s.entity(spline), rayAt),
         along = sketch::curveDerivative(s, s.entity(spline), rayAt);
    double speed = std::hypot(along.x, along.y);
    auto ray = s.line(
        s.point({contact.x + .0005, contact.y + .0005}),
        s.point({contact.x + .015 * along.x / speed + .001, contact.y + .015 * along.y / speed}));
    // Points level with and under two control points of the projected spline.
    auto level = s.point({.12, .029}), under = s.point({.091, .04});
    auto reversedAlong = [&](QString a, double ua, QString b, double ub) {
        auto u = sketch::curveDerivative(s, s.entity(a), ua),
             v = sketch::curveDerivative(s, s.entity(b), ub);
        return u.x * v.x + u.y * v.y < 0;
    };
    auto pebbleTangent = relation("CurveTangent", pebble, edge, pi / 2, lineAt(.08));
    pebbleTangent.reversed = reversedAlong(pebble, pi / 2, edge, lineAt(.08));
    auto waveTangent = relation("CurveTangent", edge, wave, lineAt(.067), .5);
    waveTangent.reversed = reversedAlong(edge, lineAt(.067), wave, .5);
    auto rayTangent = relation("CurveTangent", ray, spline, 0, rayAt);
    rayTangent.reversed = reversedAlong(ray, 0, spline, rayAt);
    for (auto c : {relation("Tangent", cap, ellipse), relation("Horizontal", cap), pebbleTangent,
                   relation("MinorRadius", pebble, {}, .005), waveTangent, rayTangent,
                   relation("Horizontal", level, left), relation("Vertical", under, right)})
        s.constraints.push_back(c);
    auto ids = [&](QString kind, QString a) {
        for (auto &c : s.constraints)
            if (c.kind == kind && c.a == a)
                return c.id;
        return QString();
    };
    auto pebbleId = ids("CurveTangent", pebble), waveId = ids("CurveTangent", edge),
         rayId = ids("CurveTangent", ray);
    auto document = fields({{"model_supports", store.featureState(doc).value("supports")},
                            {"sketches", store.sketches(doc)}});
    auto edited = model::editSupportedSketches(document, sketch::encode(drawn));
    CHECK(edited.conversions[0].copies && edited.conversions[0].conics);
    setModel(edited);
    auto related = [&](double minor) {
        auto t = find(accepted(), target.id);
        checkEllipse(t, minor);
        lineTouches(t, t.entity(cap), t.entity(ellipse));
        near(t.entity(t.entity(cap).a).point.y, .02 + minor, 1e-9);
        touching(t, pebbleId);
        touching(t, waveId);
        touching(t, rayId);
        near(t.entity(pebble).radius, .005, 1e-12);
        near(t.entity(level).point.y, .03, 1e-9);
        near(t.entity(under).point.x, .09, 1e-9);
        return t;
    };
    related(.01);

    // The generated MinorRadius, and the ellipse's focus, are read-only.
    auto blocked = [&](auto change) {
        auto copy = accepted();
        change(const_cast<sketch::Sketch &>(find(copy, target.id)));
        auto current = fields({{"model_supports", store.featureState(doc).value("supports")},
                               {"sketches", store.sketches(doc)}});
        error("UnsupportedOperation",
              [&] { model::editSupportedSketches(current, sketch::encode(copy)); });
    };
    blocked([&](sketch::Sketch &t) {
        for (auto &c : t.constraints)
            if (c.kind == "MinorRadius" && c.a == ellipse)
                c.value += .001;
    });
    blocked([&](sketch::Sketch &t) {
        std::erase_if(t.constraints,
                      [&](auto &c) { return c.kind == "MinorRadius" && c.a == ellipse; });
    });
    blocked([&](sketch::Sketch &t) { t.entity(t.entity(ellipse).b).point.x += .001; });
    blocked([&](sketch::Sketch &t) { t.entity(left).point.y += .001; });
    // The drawn ellipse's MinorRadius is not generated and stays editable.
    auto generated = model::convertedMembers(
        fields({{"model_supports", store.featureState(doc).value("supports")},
                {"sketches", store.sketches(doc)}}),
        target.id);
    auto withRelations = find(accepted(), target.id);
    for (auto &c : withRelations.constraints)
        if (c.kind == "MinorRadius")
            CHECK(model::generatedConstraint(c, generated) == (c.a == ellipse));

    // Upstream: the boss's minor semi-axis becomes 12 mm. Its edge is replaced explicitly
    // (or followed, where references follow upstream edits); the cap stays on top.
    auto changed = supports();
    auto taller = boss(ellipseBody.base.id, .012);
    taller.extrude.id = ellipseBody.extrude.id;
    changed.sketches[0] = taller.base.map();
    auto inspection = store.supportReferenceCandidates(doc, changed.map(), conversion.id, 0);
    CHECK(inspection.value("state") == "Missing" || inspection.value("state") == "Followed");
    QCborMap chosen;
    for (auto value : inspection.value("replacements").toArray())
        if (value.toMap().value("topology") == topEdge(stage(taller), GeomAbs_Ellipse))
            chosen = value.toMap();
    CHECK(!chosen.empty());
    store.execute(command("ResolveSupportReference",
                          fields({{"model", changed.map()},
                                  {"owner", conversion.id},
                                  {"slot", 0},
                                  {"replacement", chosen},
                                  {"fingerprint", inspection.value("fingerprint")}})));
    related(.012);

    // Saved and reopened with the version 4 conversion reader requirement.
    auto final = supports();
    auto sketches = store.sketches(doc);
    QDir files(filesPath);
    auto path = files.filePath("conic.cadproj");
    store.save(command("SaveProject"), path);
    store.close();
    store.open(path, "Saved");
    CHECK(supports().map() == final.map());
    CHECK(store.sketches(doc) == sketches);
    related(.012);
    {
        storage::Database database(path);
        CHECK(database.scalar("SELECT manifest FROM project_meta")
                  .toString()
                  .endsWith(";conversion-v3=1;conversion-v4=1"));
    }
    store.close();
    auto downgraded = files.filePath("downgraded.cadproj");
    CHECK(QFile::copy(path, downgraded));
    {
        storage::Database database(downgraded);
        auto manifest = database.scalar("SELECT manifest FROM project_meta").toString();
        manifest.chop(QString(";conversion-v4=1").size());
        database.run("UPDATE project_meta SET manifest=?", {manifest});
    }
    error("IncompatibleSchema", [&] { store.inspect(downgraded); });
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        splineTangency();
        serialization();
        tiltedCircle();
        parallelEllipse();
        ellipticalArcs();
        QTemporaryDir root(QDir::tempPath() + "/cad-module5-cm1-conic-conversion-XXXXXX"),
            files(QDir::tempPath() + "/cad-module5-cm1-conic-conversion-saved-XXXXXX");
        for (auto *r : {&root, &files}) {
            CHECK(r->isValid());
            QFile marker(r->filePath(".cad-test-root"));
            CHECK(marker.open(QIODevice::WriteOnly));
            marker.write("disposable\n");
        }
        modelEdges(root.path(), files.path());
    });
}
