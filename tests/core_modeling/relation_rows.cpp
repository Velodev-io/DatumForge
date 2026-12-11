// CM1 relation rows (CM-258 and CM-263), below the desktop:
//  - a version 5 conversion: a datum plane seen edge-on and a datum axis project as lines
//    that act as a line in relations (T4 p13). Its contract, its geometry, its refusals,
//    and its reader manifest through the project store, saved and reopened;
//  - the Perimeter Circle construction (T3 p6): a circle through three clicks, a point
//    clicked on its periphery, and a circle tangent to three clicked lines.
#include "SupportFixture.hpp"
#include "geometry/occt/Convert.hpp"
#include "model/SupportEditing.hpp"
#include "persistence/Database.hpp"
#include "persistence/ProjectStore.hpp"
#include "sketch/Constructions.hpp"
#include "sketch/Solver.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cmath>
using namespace cad;
using namespace support_fixture;
using sketch::fields;
namespace {
model::Conversion datumLines(QString target, std::vector<domain::GeometryReference> sources) {
    model::Conversion c;
    c.sketch = target;
    c.sources = std::move(sources);
    c.slotIdentity = true;
    c.analytic = true;
    c.conics = true;
    c.datumLines = true;
    return c;
}
void point(sketch::Vec2 actual, double x, double y, double tolerance = 1e-12) {
    near(actual.x, x, tolerance);
    near(actual.y, y, tolerance);
}
const sketch::Entity &onlyLine(const sketch::Sketch &s, QString id) {
    auto &e = s.entity(id);
    CHECK(e.kind == "Line");
    return e;
}

void contract() {
    auto c = datumLines(newId(), {ref(newId(), "Plane")});
    auto map = c.map();
    CHECK(map.value("version") == 5 && map.value("curves") == "Conic");
    CHECK(model::Conversion::parse(map).map() == map);
    auto parsed = model::Conversion::parse(map);
    CHECK(parsed.datumLines && parsed.conics && parsed.version() == 5);
    // Versions 1 to 4 have no plane or axis sources.
    auto older = map;
    older.insert(QStringLiteral("version"), 4);
    error("InvalidInput", [&] { model::Conversion::parse(older); });
    auto conic = c;
    conic.datumLines = false;
    error("InvalidInput", [&] { conic.map(); });
    auto bare = c;
    bare.conics = false;
    error("InvalidInput", [&] { bare.map(); });
    // A version 5 conversion still converts edges and curves.
    auto edge = datumLines(newId(), {ref(newId(), "Curve", newId())});
    CHECK(edge.map().value("version") == 5);
}

void datumGeometry() {
    geometry::SupportReferences scene;
    sketch::Frame right;
    right.origin = {.01, 0, 0};
    right.u = {0, 1, 0};
    right.v = {0, 0, 1};
    auto plane = newId(), axis = newId(), tilted = newId(), normal = newId();
    scene.planes[plane] = right;
    sketch::Frame slanted;
    slanted.u = {1, 0, 0};
    slanted.v = {0, std::sqrt(.5), std::sqrt(.5)};
    scene.planes[tilted] = slanted;
    // The X axis lifted 5 mm along Y and 30 mm along Z: its trace is y = 5 mm.
    scene.axes[axis] = {{.02, .005, .03}, {1, 0, 0}};
    scene.axes[normal] = {{0, 0, 0}, {0, 0, 1}};
    sketch::Sketch target;
    auto c = datumLines(target.id, {ref(plane, "Plane"), ref(axis, "Axis")});
    auto out = geometry::convert(c, target.frame, scene);
    CHECK(out.entities.size() == 6 && out.constraints.size() == 4);
    auto identity = [&](QString role) {
        return QUuid::createUuidV5(QUuid(c.id), role.toUtf8()).toString(QUuid::WithoutBraces);
    };
    // The edge-on plane x = 10 mm: a 100 mm line along Y through (10, 0) mm.
    auto &trace = onlyLine(out, identity("curve/slot/0"));
    CHECK(trace.a == identity("slot/0/start") && trace.b == identity("slot/0/end"));
    point(out.entity(trace.a).point, .01, -.05);
    point(out.entity(trace.b).point, .01, .05);
    // The axis: a 100 mm line along X through (0, 5) mm, the point nearest the origin.
    auto &along = onlyLine(out, identity("curve/slot/1"));
    point(out.entity(along.a).point, -.05, .005);
    point(out.entity(along.b).point, .05, .005);
    // Every end point is Fixed: the traces are read-only, like projected edges.
    for (auto &e : out.entities)
        if (e.kind == "Point")
            CHECK(std::any_of(out.constraints.begin(), out.constraints.end(),
                              [&](auto &f) { return f.kind == "Fixed" && f.a == e.id; }));
    out.validate();
    CHECK(geometry::convert(c, target.frame, scene).map() == out.map());

    // Refusals: a plane not edge-on, an axis normal to the sketch, and a version 4
    // conversion given a plane.
    error("InvalidGeometry", [&] {
        geometry::convert(datumLines(target.id, {ref(tilted, "Plane")}), target.frame, scene);
    });
    error("InvalidGeometry", [&] {
        geometry::convert(datumLines(target.id, {ref(normal, "Axis")}), target.frame, scene);
    });
    auto v4 = datumLines(target.id, {ref(plane, "Plane")});
    v4.datumLines = false;
    // The contract refuses it before any geometry is made.
    error("InvalidInput", [&] { geometry::convert(v4, target.frame, scene); });
}

// A Perimeter Circle and the solve of its relations.
sketch::Sketch solved(const sketch::Sketch &s) {
    auto out = sketch::evaluate(sketch::encode({s}), sketch::encode({s}), true);
    return sketch::parse(out.value("sketches").toArray())[0];
}
void fixAll(sketch::Sketch &s, const QStringList &points) {
    for (auto id : points) {
        sketch::Constraint f;
        f.kind = "Fixed";
        f.a = id;
        f.value = s.entity(id).point.x;
        f.second = s.entity(id).point.y;
        s.constraints.push_back(f);
    }
}
double offLine(sketch::Vec2 p, sketch::Vec2 a, sketch::Vec2 b) {
    return std::abs((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)) / sketch::length(a, b);
}
void perimeterCircle() {
    // Three free clicks: the circle through them, and nothing else.
    {
        sketch::Sketch s;
        auto id = sketch::createPerimeterCircle(s, {{{.03, 0}, {0, .03}, {-.03, 0}}}, {});
        auto &c = s.entity(id);
        CHECK(c.kind == "Circle" && s.constraints.empty() && s.entities.size() == 2);
        point(s.entity(c.a).point, 0, 0);
        near(c.radius, .03);
        s.validate();
    }
    // Collinear or repeated clicks are refused.
    {
        sketch::Sketch s;
        error("InvalidGeometry",
              [&] { sketch::createPerimeterCircle(s, {{{0, 0}, {.01, .01}, {.02, .02}}}, {}); });
        error("InvalidGeometry",
              [&] { sketch::createPerimeterCircle(s, {{{0, 0}, {0, 0}, {.02, .02}}}, {}); });
        CHECK(s.entities.empty());
    }
    // A click on an existing point puts the point on the circle (Coincident).
    {
        sketch::Sketch s;
        auto p = s.point({.05, .01});
        fixAll(s, {p});
        auto id =
            sketch::createPerimeterCircle(s, {{{.05, .01}, {.01, .05}, {-.03, .01}}}, {p, {}, {}});
        CHECK(std::any_of(s.constraints.begin(), s.constraints.end(), [&](auto &c) {
            return c.kind == "Coincident" && c.a == p && c.b == id;
        }));
        auto out = solved(s);
        auto &c = out.entity(id);
        near(sketch::length(out.entity(c.a).point, out.entity(p).point), c.radius, 1e-9);
    }
    // Three lines of a triangle, clicked near their middles: the inscribed circle, with a
    // Tangent relation to each line.
    sketch::Sketch s;
    auto a = s.point({0, 0}), b = s.point({.06, 0}), c = s.point({0, .08});
    auto ab = s.line(a, b), bc = s.line(b, c), ca = s.line(c, a);
    fixAll(s, {a, b, c});
    auto id =
        sketch::createPerimeterCircle(s, {{{.03, .001}, {.03, .041}, {.001, .04}}}, {ab, bc, ca});
    auto &circle = s.entity(id);
    // The 60-80-100 mm triangle's inradius is (60 + 80 - 100) / 2 = 20 mm, at (20, 20) mm.
    near(circle.radius, .02, 1e-12);
    point(s.entity(circle.a).point, .02, .02);
    int tangents = 0;
    for (auto &k : s.constraints)
        tangents += k.kind == "Tangent" && k.b == id && QStringList{ab, bc, ca}.contains(k.a);
    CHECK(tangents == 3);
    auto out = solved(s);
    auto &solvedCircle = out.entity(id);
    for (auto line : {ab, bc, ca}) {
        auto &l = out.entity(line);
        near(
            offLine(out.entity(solvedCircle.a).point, out.entity(l.a).point, out.entity(l.b).point),
            solvedCircle.radius, 1e-9);
    }
    // Clicks on the far side of AB's extension and on the other two lines' extensions pick
    // the escribed circle opposite C instead: below AB.
    {
        sketch::Sketch t;
        auto a = t.point({0, 0}), b = t.point({.06, 0}), c = t.point({0, .08});
        auto ab = t.line(a, b), bc = t.line(b, c), ca = t.line(c, a);
        auto id =
            sketch::createPerimeterCircle(t, {{{.03, 0}, {.09, -.04}, {0, -.03}}}, {ab, bc, ca});
        auto &e = t.entity(id);
        CHECK(t.entity(e.a).point.y < 0);
        for (auto line : {ab, bc, ca}) {
            auto &l = t.entity(line);
            near(offLine(t.entity(e.a).point, t.entity(l.a).point, t.entity(l.b).point), e.radius,
                 1e-12);
        }
    }
    // One line and two free clicks: the circle starts through the clicks and the solve
    // makes it tangent to the line.
    {
        sketch::Sketch t;
        auto a = t.point({-.05, 0}), b = t.point({.05, 0});
        auto line = t.line(a, b);
        fixAll(t, {a, b});
        auto id = sketch::createPerimeterCircle(t, {{{0, .001}, {.02, .02}, {-.02, .02}}},
                                                {line, {}, {}});
        auto out = solved(t);
        auto &e = out.entity(id);
        near(std::abs(out.entity(e.a).point.y), e.radius, 1e-9);
    }
    // Three parallel lines have no tangent circle.
    {
        sketch::Sketch t;
        QStringList lines;
        for (double y : {0., .01, .02})
            lines << t.line(t.point({0, y}), t.point({.05, y}));
        error("InvalidGeometry", [&] {
            sketch::createPerimeterCircle(t, {{{.01, 0}, {.02, .01}, {.03, .02}}},
                                          {lines[0], lines[1], lines[2]});
        });
    }
}

// Through the project store: a datum plane (offset 10 mm from the Right plane) and the X
// axis converted into a new sketch; the version 5 reader manifest is saved, required, and
// a sketch with drawn geometry related to the traces is accepted and reopened.
void store(const QString &rootPath, const QString &filesPath) {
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
    store.execute(command("CreateDocument", fields({{"id", doc},
                                                    {"properties_entity", newId()},
                                                    {"name", "Datum lines"},
                                                    {"type", "Part"},
                                                    {"units", "mm"}})));
    model::Datum yz, offset, x;
    yz.kind = offset.kind = "DatumPlane";
    yz.mode = "Principal";
    yz.parameters = fields({{"plane", "YZ"}});
    offset.mode = "Offset";
    offset.references = {ref(yz.id, "Plane")};
    offset.parameters = fields({{"distance", .01}, {"count", 1}});
    x.kind = "DatumAxis";
    x.mode = "Principal";
    x.parameters = fields({{"axis", "X"}});
    sketch::Sketch target;
    auto conversion = datumLines(target.id, {ref(offset.id, "Plane"), ref(x.id, "Axis")});
    model::SupportDefinition definition;
    definition.document = doc;
    definition.sketches = sketch::encode({target});
    definition.datums = {yz, offset, x};
    definition.conversions = {conversion};
    definition.sequence();
    store.execute(command("SetModelSupports", fields({{"model", definition.map()}})));
    auto find = [&] {
        for (auto &s : sketch::parse(store.sketches(doc)))
            if (s.id == target.id)
                return s;
        throw std::runtime_error("Target sketch missing");
    };
    auto converted = find();
    QString plane, axis;
    for (auto &e : converted.entities)
        if (e.kind == "Line")
            (std::abs(converted.entity(e.a).point.x - .01) < 1e-12 ? plane : axis) = e.id;
    CHECK(!plane.isEmpty() && !axis.isEmpty());
    point(converted.entity(converted.entity(plane).a).point, .01, -.05);
    point(converted.entity(converted.entity(axis).a).point, -.05, 0);

    // Drawn lines related to the traces, as the relation list would add them: Parallel to
    // the plane's trace, Collinear with the axis, Equal to the axis trace.
    auto withLines = converted;
    auto p = withLines.point({.03, .01}), q = withLines.point({.035, .04});
    auto r = withLines.point({-.02, .003}), t = withLines.point({.02, -.004});
    auto upright = withLines.line(p, q), level = withLines.line(r, t);
    auto relate = [&](QString kind, QString a, QString b) {
        sketch::Constraint c;
        c.kind = kind;
        c.a = a;
        c.b = b;
        withLines.constraints.push_back(c);
    };
    relate("Parallel", upright, plane);
    relate("Collinear", level, axis);
    relate("Equal", upright, axis);
    // The desktop's path: the edited sketches go back without their generated members.
    auto sketches = sketch::parse(store.sketches(doc));
    for (auto &s : sketches)
        if (s.id == target.id)
            s = withLines;
    auto edited = model::editSupportedSketches(
        fields({{"model_supports", store.featureState(doc).value("supports")},
                {"sketches", store.sketches(doc)}}),
        sketch::encode(sketches));
    store.execute(command("SetModelSupports", fields({{"model", edited.map()}})));
    auto accepted = find();
    auto &u = accepted.entity(upright), &l = accepted.entity(level);
    near(accepted.entity(u.a).point.x, accepted.entity(u.b).point.x, 1e-9);
    near(sketch::length(accepted.entity(u.a).point, accepted.entity(u.b).point), .1, 1e-9);
    near(accepted.entity(l.a).point.y, 0, 1e-9);
    near(accepted.entity(l.b).point.y, 0, 1e-9);
    // The traces did not move.
    point(accepted.entity(accepted.entity(plane).b).point, .01, .05);
    point(accepted.entity(accepted.entity(axis).b).point, .05, 0);

    auto supports = store.featureState(doc).value("supports").toMap();
    auto all = store.sketches(doc);
    QDir files(filesPath);
    auto path = files.filePath("datum-lines.cadproj");
    store.save(command("SaveProject"), path);
    store.close();
    store.open(path, "Saved");
    CHECK(store.featureState(doc).value("supports").toMap() == supports);
    CHECK(store.sketches(doc) == all);
    {
        storage::Database database(path);
        CHECK(database.scalar("SELECT manifest FROM project_meta")
                  .toString()
                  .endsWith(";conversion-v4=1;conversion-v5=1"));
    }
    store.close();
    auto downgraded = files.filePath("downgraded.cadproj");
    CHECK(QFile::copy(path, downgraded));
    {
        storage::Database database(downgraded);
        auto manifest = database.scalar("SELECT manifest FROM project_meta").toString();
        manifest.chop(QString(";conversion-v5=1").size());
        database.run("UPDATE project_meta SET manifest=?", {manifest});
    }
    error("IncompatibleSchema", [&] { store.inspect(downgraded); });
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        contract();
        datumGeometry();
        perimeterCircle();
        QTemporaryDir root(QDir::tempPath() + "/cad-module5-cm1-relation-rows-XXXXXX"),
            files(QDir::tempPath() + "/cad-module5-cm1-relation-rows-saved-XXXXXX");
        for (auto *r : {&root, &files}) {
            CHECK(r->isValid());
            QFile marker(r->filePath(".cad-test-root"));
            CHECK(marker.open(QIODevice::WriteOnly));
            marker.write("disposable\n");
        }
        store(root.path(), files.path());
    });
}
