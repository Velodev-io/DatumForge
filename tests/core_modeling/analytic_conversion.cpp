// CM1 analytic conversions. A version 3 conversion keeps a circular source whose axis is
// parallel to the target normal circular: a Circle or Arc with a Fixed centre and generated
// Diameter, or Radius, StartAngle and Sweep, dimensions. Drawn circles and arcs in the same
// sketch can then be Concentric and Coradial with it. The generated dimensions are read-only; a
// tilted circle still converts to a spline, and a version 1 or 2 conversion keeps splines.
#include "SupportFixture.hpp"
#include "geometry/occt/Convert.hpp"
#include "model/SupportEditing.hpp"
#include "persistence/Database.hpp"
#include "persistence/ProjectStore.hpp"
#include "sketch/ArcGeometry.hpp"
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
const sketch::Constraint &dimension(const sketch::Sketch &s, QString curve, QString kind) {
    auto it = std::find_if(s.constraints.begin(), s.constraints.end(),
                           [&](auto &c) { return c.a == curve && c.kind == kind; });
    CHECK(it != s.constraints.end());
    CHECK(it->id == derived(curve, kind.toLower()) && it->driving && it->b.isEmpty());
    return *it;
}
double angle(double value) {
    return std::remainder(value, 2 * pi);
}
void point(sketch::Vec2 actual, double x, double y, double tolerance = 1e-12) {
    near(actual.x, x, tolerance);
    near(actual.y, y, tolerance);
}
// The two end points of a projected arc, as an unordered pair.
void ends(const sketch::Sketch &s, const sketch::Entity &arc, sketch::Vec2 p, sketch::Vec2 q) {
    auto a = sketch::curveEnd(s, arc, 0), b = sketch::curveEnd(s, arc, 1);
    if (sketch::length(a, p) > sketch::length(a, q))
        std::swap(a, b);
    point(a, p.x, p.y);
    point(b, q.x, q.y);
}

void serialization() {
    model::Conversion c;
    c.sketch = newId();
    c.sources = {ref(newId(), "Curve", newId())};
    c.slotIdentity = true;
    c.analytic = true;
    auto map = c.map();
    CHECK(map.value("version") == 3 && map.value("curves") == "Analytic");
    CHECK(model::Conversion::parse(map).map() == map);
    CHECK(model::Conversion::parse(map).analytic);
    // Analytic curves alone also need version 3.
    c.slotIdentity = false;
    CHECK(c.map().value("version") == 3 && !c.map().contains(QStringLiteral("identity")));
    CHECK(model::Conversion::parse(c.map()).map() == c.map());
    auto missing = map;
    missing.remove(QStringLiteral("curves"));
    bool refused = false;
    try {
        model::Conversion::parse(missing);
    } catch (...) {
        refused = true;
    }
    CHECK(refused);
    auto other = map;
    other.insert(QStringLiteral("curves"), "Spline");
    error("InvalidInput", [&] { model::Conversion::parse(other); });
    auto older = map;
    older.insert(QStringLiteral("version"), 2);
    refused = false;
    try {
        model::Conversion::parse(older);
    } catch (...) {
        refused = true;
    }
    CHECK(refused);
}

// A parallel circle, rotated, scaled and moved by the conversion transform.
void parallelCircle() {
    geometry::SupportReferences scene;
    sketch::Sketch source, target;
    source.frame.origin[2] = .04;
    auto circle = source.circle(source.point({.01, .002}), .01);
    scene.sketches[source.id] = source;
    model::Conversion c;
    c.sketch = target.id;
    c.sources = {ref(source.id, "Curve", circle)};
    c.slotIdentity = true;
    c.analytic = true;
    c.angle = pi / 2;
    c.scale = .5;
    c.translation = {.01, .02};
    auto out = geometry::convert(c, target.frame, scene);
    CHECK(out.entities.size() == 2 && out.constraints.size() == 2);
    auto &e = only(out, "Circle");
    CHECK(e.id == QUuid::createUuidV5(QUuid(c.id), QByteArray("curve/slot/0"))
                      .toString(QUuid::WithoutBraces));
    CHECK(e.construction == c.construction);
    near(e.radius, .005);
    // (.01, .002) rotated a quarter turn, halved and moved: (-.001, .005) + (.01, .02).
    point(out.entity(e.a).point, .009, .025);
    CHECK(e.a == derived(c.id, "slot/0/center"));
    near(dimension(out, e.id, "Diameter").value, .01);
    auto &fixed = dimension(out, e.a, "Fixed");
    near(fixed.value, .009);
    near(fixed.second, .025);
    CHECK(geometry::convert(c, target.frame, scene).map() == out.map());
    out.validate();

    // Without the version 3 flag the same circle is still a spline.
    c.analytic = false;
    CHECK(only(geometry::convert(c, target.frame, scene), "Spline").kind == "Spline");

    // A tilted circle projects to an ellipse: still a spline.
    c.analytic = true;
    c.angle = 0;
    c.scale = 1;
    c.translation = {};
    source.frame.v = {0, .5, std::sqrt(.75)};
    scene.sketches[source.id] = source;
    auto tilted = geometry::convert(c, target.frame, scene);
    CHECK(only(tilted, "Spline").kind == "Spline");
    CHECK(std::none_of(tilted.constraints.begin(), tilted.constraints.end(),
                       [](auto &k) { return k.kind == "Diameter"; }));
}

// A parallel arc keeps its end points; a source facing away from the target still yields a
// counter-clockwise sketch arc between the same end points.
void parallelArcs() {
    for (bool facing : {true, false}) {
        geometry::SupportReferences scene;
        sketch::Sketch source, target;
        source.frame.origin = {.003, -.004, .02};
        if (!facing)
            source.frame.v = {0, -1, 0};
        auto center = source.point({.01, .02});
        auto arc = source.arc(center, .01, .3, 1.2);
        scene.sketches[source.id] = source;
        model::Conversion c;
        c.sketch = target.id;
        c.sources = {ref(source.id, "Curve", arc)};
        c.slotIdentity = true;
        c.analytic = true;
        auto out = geometry::convert(c, target.frame, scene);
        CHECK(out.entities.size() == 2 && out.constraints.size() == 4);
        auto &e = only(out, "Arc");
        near(e.radius, .01);
        near(e.sweep, 1.2, 1e-12);
        auto world = [&](sketch::Vec2 p) {
            auto w = source.frame.world(p);
            return sketch::Vec2{w[0], w[1]};
        };
        auto c3 = world(source.entity(center).point);
        point(out.entity(e.a).point, c3.x, c3.y);
        ends(out, e, world(sketch::curveEnd(source, source.entity(arc), 0)),
             world(sketch::curveEnd(source, source.entity(arc), 1)));
        near(angle(e.start), angle(facing ? .3 : -1.5), 1e-12);
        near(dimension(out, e.id, "Radius").value, .01);
        near(dimension(out, e.id, "StartAngle").value, e.start);
        near(dimension(out, e.id, "Sweep").value, e.sweep);
        out.validate();
    }
}

// The edges of the top face at Z = 10 mm: the hole's circle and the end's half circle.
QString topCircle(const TopoDS_Shape &body, double radius, bool full) {
    QString found;
    TopTools_IndexedMapOfShape edges;
    TopExp::MapShapes(body, TopAbs_EDGE, edges);
    for (int i = 1; i <= edges.Extent(); ++i) {
        BRepAdaptor_Curve curve(TopoDS::Edge(edges(i)));
        if (curve.GetType() != GeomAbs_Circle ||
            std::abs(curve.Circle().Location().Z() - 10) > 1e-9 ||
            std::abs(curve.Circle().Radius() - radius * 1000) > 1e-9)
            continue;
        bool closed = curve.LastParameter() - curve.FirstParameter() > 2 * pi - 1e-9;
        if (closed != full)
            continue;
        CHECK(found.isEmpty());
        found = geometry::supportToken(edges(i));
    }
    CHECK(!found.isEmpty());
    return found;
}
struct Body {
    sketch::Sketch base;
    features::Feature extrude;
};
// A D-shaped plate: a 40 mm edge on Y = 0 closed by a half circle of 20 mm radius about
// (20, 0), with a 4 mm hole about (20, holeY); 10 mm high.
Body plate(QString sketchId, QString featureId, double holeY) {
    Body b;
    b.base.id = sketchId;
    auto left = b.base.point({0, 0}), right = b.base.point({.04, 0});
    b.base.line(left, right);
    b.base.arc(b.base.point({.02, 0}), .02, 0, pi);
    b.base.circle(b.base.point({.02, holeY}), .004);
    b.extrude.id = featureId;
    b.extrude.parameters = fields({{"sketch", sketchId},
                                   {"operation", "NewBody"},
                                   {"target", ""},
                                   {"depth", .01},
                                   {"extent", "Forward"}});
    return b;
}
TopoDS_Shape stage(const Body &b) {
    auto part = kernel::Part::build(sketch::encode({b.base}), features::encode({b.extrude}));
    return part.stages.value(b.extrude.id);
}
const sketch::Sketch &find(const std::vector<sketch::Sketch> &all, QString id) {
    auto it = std::find_if(all.begin(), all.end(), [&](auto &s) { return s.id == id; });
    CHECK(it != all.end());
    return *it;
}
sketch::Constraint relation(QString kind, QString a, QString b = {}, double value = 0) {
    sketch::Constraint c;
    c.kind = kind;
    c.a = a;
    c.b = b;
    c.value = value;
    return c;
}

// Model edges through the project store: relations, read-only dimensions, an explicit
// repair after an upstream change, save, reopen and the reader requirement.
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
                                                    {"name", "Analytic conversion"},
                                                    {"type", "Part"},
                                                    {"units", "mm"}})));
    auto sketchId = newId(), featureId = newId();
    auto original = plate(sketchId, featureId, .008);
    auto hole = ref(featureId, "Edge"), end = ref(featureId, "Edge");
    hole.topology = topCircle(stage(original), .004, true);
    end.topology = topCircle(stage(original), .02, false);

    // A sketch 10 mm above the top face, with the hole and the end converted into it.
    sketch::Sketch target;
    target.frame.origin = {0, 0, .02};
    model::Conversion conversion;
    conversion.sketch = target.id;
    conversion.sources = {hole, end};
    conversion.slotIdentity = true;
    conversion.analytic = true;
    model::SupportDefinition definition;
    definition.document = doc;
    definition.sketches = sketch::encode({original.base, target});
    definition.features = features::encode({original.extrude});
    definition.conversions = {conversion};
    definition.history = {sketchId, featureId, conversion.id, target.id};
    setModel(definition);
    auto converted = find(accepted(), target.id);
    auto circle = only(converted, "Circle").id, arc = only(converted, "Arc").id;
    CHECK(converted.entities.size() == 4 && converted.constraints.size() == 6);
    auto check = [&](double holeY) {
        auto s = find(accepted(), target.id);
        point(s.entity(s.entity(circle).a).point, .02, holeY, 1e-9);
        near(s.entity(circle).radius, .004, 1e-12);
        near(dimension(s, circle, "Diameter").value, .008, 1e-12);
        auto &e = s.entity(arc);
        point(s.entity(e.a).point, .02, 0, 1e-9);
        near(e.radius, .02, 1e-12);
        near(e.sweep, pi, 1e-9);
        near(angle(e.start), 0, 1e-9);
        near(dimension(s, arc, "Radius").value, .02, 1e-12);
        near(dimension(s, arc, "Sweep").value, e.sweep, 1e-12);
        near(dimension(s, arc, "StartAngle").value, e.start, 1e-12);
        return s;
    };
    check(.008);

    // Drawn geometry related to the converted circle and arc.
    auto drawn = accepted();
    auto &s = const_cast<sketch::Sketch &>(find(drawn, target.id));
    auto ring = s.circle(s.point({.021, .009}), .006);
    auto band = s.arc(s.point({.019, .001}), .015, .4, 1.6);
    // An arc concentric with the hole and a circle coradial with it.
    auto rim = s.arc(s.point({.022, .006}), .009, 3.5, 2.2);
    auto copy = s.circle(s.point({.018, .011}), .003);
    for (auto c : {relation("Concentric", ring, circle), relation("Radius", ring, {}, .006),
                   relation("Coradial", band, arc), relation("Concentric", rim, circle),
                   relation("Radius", rim, {}, .009), relation("Coradial", copy, circle)})
        s.constraints.push_back(c);
    auto document = fields({{"model_supports", store.featureState(doc).value("supports")},
                            {"sketches", store.sketches(doc)}});
    auto edited = model::editSupportedSketches(document, sketch::encode(drawn));
    CHECK(edited.conversions[0].copies && edited.conversions[0].analytic);
    setModel(edited);
    auto related = [&](double holeY) {
        auto s = check(holeY);
        point(s.entity(s.entity(ring).a).point, .02, holeY, 1e-9);
        near(s.entity(ring).radius, .006, 1e-12);
        point(s.entity(s.entity(band).a).point, .02, 0, 1e-9);
        near(s.entity(band).radius, .02, 1e-12);
        point(s.entity(s.entity(rim).a).point, .02, holeY, 1e-9);
        near(s.entity(rim).radius, .009, 1e-12);
        point(s.entity(s.entity(copy).a).point, .02, holeY, 1e-9);
        near(s.entity(copy).radius, .004, 1e-12);
    };
    related(.008);

    // The generated dimensions are read-only with their circle and arc.
    auto blocked = [&](auto change) {
        auto copy = accepted();
        change(const_cast<sketch::Sketch &>(find(copy, target.id)));
        auto current = fields({{"model_supports", store.featureState(doc).value("supports")},
                               {"sketches", store.sketches(doc)}});
        error("UnsupportedOperation",
              [&] { model::editSupportedSketches(current, sketch::encode(copy)); });
    };
    for (QString kind : {"Diameter", "Radius", "StartAngle", "Sweep"}) {
        blocked([&](sketch::Sketch &t) {
            for (auto &c : t.constraints)
                if (c.kind == kind && (c.a == circle || c.a == arc))
                    c.value += .001;
        });
        blocked([&](sketch::Sketch &t) {
            std::erase_if(t.constraints,
                          [&](auto &c) { return c.kind == kind && (c.a == circle || c.a == arc); });
        });
    }
    blocked([&](sketch::Sketch &t) {
        for (auto &c : t.constraints)
            if (c.kind == "Diameter" && c.a == circle)
                c.driving = false;
    });
    blocked([&](sketch::Sketch &t) { t.entity(circle).radius = .005; });
    auto generated = model::convertedMembers(
        fields({{"model_supports", store.featureState(doc).value("supports")},
                {"sketches", store.sketches(doc)}}),
        target.id);
    // The two Fixed centres and four dimensions are generated; the drawn relations are not.
    int count = 0;
    auto withRelations = find(accepted(), target.id);
    for (auto &c : withRelations.constraints) {
        bool drawnRelation = c.a == ring || c.a == band || c.a == rim || c.a == copy;
        CHECK(!(drawnRelation && model::generatedConstraint(c, generated)));
        count += model::generatedConstraint(c, generated);
    }
    CHECK(count == 6);

    // Upstream: the hole moves 2 mm. Its edge is replaced explicitly (or followed, where
    // references follow upstream edits); the drawn ring stays concentric.
    auto moved = supports();
    auto shifted = plate(sketchId, featureId, .01);
    moved.sketches[0] = shifted.base.map();
    auto inspection = store.supportReferenceCandidates(doc, moved.map(), conversion.id, 0);
    CHECK(inspection.value("state") == "Missing" || inspection.value("state") == "Followed");
    QCborMap chosen;
    for (auto value : inspection.value("replacements").toArray())
        if (value.toMap().value("topology") == topCircle(stage(shifted), .004, true))
            chosen = value.toMap();
    CHECK(!chosen.empty());
    store.execute(command("ResolveSupportReference",
                          fields({{"model", moved.map()},
                                  {"owner", conversion.id},
                                  {"slot", 0},
                                  {"replacement", chosen},
                                  {"fingerprint", inspection.value("fingerprint")}})));
    related(.01);
    auto repaired = find(accepted(), target.id);
    CHECK(repaired.entity(circle).kind == "Circle" && repaired.entity(arc).kind == "Arc");

    // Saved and reopened with the version 3 conversion reader requirement.
    auto final = supports();
    auto sketches = store.sketches(doc);
    QDir files(filesPath);
    auto path = files.filePath("analytic.cadproj");
    store.save(command("SaveProject"), path);
    store.close();
    store.open(path, "Saved");
    CHECK(supports().map() == final.map());
    CHECK(store.sketches(doc) == sketches);
    related(.01);
    {
        storage::Database database(path);
        CHECK(database.scalar("SELECT manifest FROM project_meta")
                  .toString()
                  .endsWith(";conversion-v2=1;conversion-v3=1"));
    }
    store.close();
    auto downgraded = files.filePath("downgraded.cadproj");
    CHECK(QFile::copy(path, downgraded));
    {
        storage::Database database(downgraded);
        auto manifest = database.scalar("SELECT manifest FROM project_meta").toString();
        manifest.chop(QString(";conversion-v3=1").size());
        database.run("UPDATE project_meta SET manifest=?", {manifest});
    }
    error("IncompatibleSchema", [&] { store.inspect(downgraded); });
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        serialization();
        parallelCircle();
        parallelArcs();
        QTemporaryDir root(QDir::tempPath() + "/cad-module5-cm1-analytic-conversion-XXXXXX"),
            files(QDir::tempPath() + "/cad-module5-cm1-analytic-conversion-saved-XXXXXX");
        for (auto *r : {&root, &files}) {
            CHECK(r->isValid());
            QFile marker(r->filePath(".cad-test-root"));
            CHECK(marker.open(QIODevice::WriteOnly));
            marker.write("disposable\n");
        }
        modelEdges(root.path(), files.path());
    });
}
