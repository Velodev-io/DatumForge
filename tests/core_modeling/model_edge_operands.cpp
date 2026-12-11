// CM1 projected model-edge and external-vertex operands, through the project store.
// A body edge and a body vertex are converted into a sketch; drawn geometry in the same
// sketch is related to the projections (a point on the edge; distance, horizontal and
// vertical alignment to the vertex; a circle concentric with the vertex; an arc tangent to
// the edge). The converted members stay
// read-only, the relations survive an explicit repair of each source after an upstream
// change, and the result is saved and reopened.
#include "SupportFixture.hpp"
#include "geometry/occt/SupportReferences.hpp"
#include "model/SupportEditing.hpp"
#include "persistence/Database.hpp"
#include "persistence/ProjectStore.hpp"
#include <BRep_Tool.hxx>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <cmath>
using namespace cad;
using namespace support_fixture;
using sketch::fields;
namespace {
struct Box {
    sketch::Sketch base;
    features::Feature extrude;
};
// The base box: width × height in X and Y, 10 mm high from Z = 0.
Box box(QString sketchId, QString featureId, double width, double height) {
    Box b;
    b.base.id = sketchId;
    b.base.rectangle({0, 0}, {width, height});
    b.extrude.id = featureId;
    b.extrude.parameters = fields({{"sketch", sketchId},
                                   {"operation", "NewBody"},
                                   {"target", ""},
                                   {"depth", .01},
                                   {"extent", "Forward"}});
    return b;
}
TopoDS_Shape stage(const Box &b) {
    auto part = kernel::Part::build(sketch::encode({b.base}), features::encode({b.extrude}));
    return part.stages.value(b.extrude.id);
}
// The top edge along X at Y = 0, Z = 10 mm.
QString frontTopEdge(const Box &b) {
    QString found;
    TopTools_IndexedMapOfShape edges;
    TopExp::MapShapes(stage(b), TopAbs_EDGE, edges);
    for (int i = 1; i <= edges.Extent(); ++i) {
        TopoDS_Vertex first, last;
        TopExp::Vertices(TopoDS::Edge(edges(i)), first, last);
        auto p = BRep_Tool::Pnt(first), q = BRep_Tool::Pnt(last);
        if (std::abs(p.Y()) < 1e-9 && std::abs(q.Y()) < 1e-9 && std::abs(p.Z() - 10) < 1e-9 &&
            std::abs(q.Z() - 10) < 1e-9) {
            CHECK(found.isEmpty());
            found = geometry::supportToken(edges(i));
        }
    }
    CHECK(!found.isEmpty());
    return found;
}
// The top vertex at X = 0, Y = height.
QString backTopVertex(const Box &b, double height) {
    QString found;
    for (TopExp_Explorer it(stage(b), TopAbs_VERTEX); it.More(); it.Next()) {
        auto p = BRep_Tool::Pnt(TopoDS::Vertex(it.Current()));
        if (std::abs(p.X()) < 1e-9 && std::abs(p.Y() - height * 1000) < 1e-9 &&
            std::abs(p.Z() - 10) < 1e-9)
            found = geometry::supportToken(it.Current());
    }
    CHECK(!found.isEmpty());
    return found;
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
void point(const sketch::Sketch &s, QString id, double x, double y) {
    near(s.entity(id).point.x, x, 1e-9);
    near(s.entity(id).point.y, y, 1e-9);
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        QTemporaryDir root(QDir::tempPath() + "/cad-module5-cm1-model-edge-operands-XXXXXX"),
            files(QDir::tempPath() + "/cad-module5-cm1-model-edge-operands-saved-XXXXXX");
        for (auto *r : {&root, &files}) {
            CHECK(r->isValid());
            QFile marker(r->filePath(".cad-test-root"));
            CHECK(marker.open(QIODevice::WriteOnly));
            marker.write("disposable\n");
        }
        storage::ProjectStore store(root.path());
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
            return model::SupportDefinition::parse(
                store.featureState(doc).value("supports").toMap());
        };
        auto accepted = [&] { return sketch::parse(store.sketches(doc)); };
        store.execute(command("CreateDocument", fields({{"id", doc},
                                                        {"properties_entity", newId()},
                                                        {"name", "Model-edge operands"},
                                                        {"type", "Part"},
                                                        {"units", "mm"}})));
        auto sketchId = newId(), featureId = newId();
        auto original = box(sketchId, featureId, .04, .03);
        auto edge = ref(featureId, "Edge"), vertex = ref(featureId, "Vertex");
        edge.topology = frontTopEdge(original);
        vertex.topology = backTopVertex(original, .03);

        // A sketch 10 mm above the top face, with the edge and the vertex converted into it.
        sketch::Sketch target;
        target.frame.origin = {0, 0, .02};
        model::Conversion conversion;
        conversion.sketch = target.id;
        conversion.sources = {edge, vertex};
        conversion.construction = true;
        conversion.slotIdentity = true;
        model::SupportDefinition definition;
        definition.document = doc;
        definition.sketches = sketch::encode({original.base, target});
        definition.features = features::encode({original.extrude});
        definition.conversions = {conversion};
        definition.history = {sketchId, featureId, conversion.id, target.id};
        CHECK(model::Conversion::parse(conversion.map()).map() == conversion.map());
        setModel(definition);
        auto converted = find(accepted(), target.id);
        CHECK(converted.entities.size() == 4 && converted.constraints.size() == 3);
        QString projectedEdge, projectedVertex, edgeStart;
        for (auto &e : converted.entities)
            if (e.kind == "Line") {
                projectedEdge = e.id;
                edgeStart = e.a;
            }
        for (auto &e : converted.entities)
            if (e.kind == "Point" && e.id != converted.entity(projectedEdge).a &&
                e.id != converted.entity(projectedEdge).b)
                projectedVertex = e.id;
        CHECK(!projectedEdge.isEmpty() && !projectedVertex.isEmpty());
        point(converted, projectedVertex, 0, .03);
        near(sketch::length(converted.entity(converted.entity(projectedEdge).a).point,
                            converted.entity(converted.entity(projectedEdge).b).point),
             .04, 1e-12);

        // Draw in the converted sketch and relate the drawing to the projections.
        auto drawn = accepted();
        auto &s = const_cast<sketch::Sketch &>(find(drawn, target.id));
        auto p1 = s.point({.037, .002}), p2 = s.point({.036, .028});
        s.line(p1, p2);
        auto c1 = s.point({.001, .029}), q = s.point({.038, .005}), r = s.point({.002, .006});
        // The arc below its centre: the side that touches the edge.
        auto ring = s.circle(c1, .006), touching = s.arc(q, .0045, -2.5, 1.8);
        auto onEdge = relation("Coincident", p1, projectedEdge);
        auto fromVertex = relation("Distance", p1, projectedVertex, .05);
        auto level = relation("Horizontal", p2, projectedVertex);
        auto plumb = relation("Vertical", p1, p2);
        auto concentric = relation("Concentric", ring, projectedVertex);
        auto ringRadius = relation("Radius", ring, {}, .005);
        auto tangent = relation("Tangent", projectedEdge, touching);
        auto touchingRadius = relation("Radius", touching, {}, .004);
        auto above = relation("Vertical", q, p1);
        auto underVertex = relation("Vertical", r, projectedVertex);
        auto besideQ = relation("Horizontal", r, q);
        for (auto c : {onEdge, fromVertex, level, plumb, concentric, ringRadius, tangent,
                       touchingRadius, above, underVertex, besideQ})
            s.constraints.push_back(c);
        auto document = fields({{"model_supports", store.featureState(doc).value("supports")},
                                {"sketches", store.sketches(doc)}});
        auto edited = model::editSupportedSketches(document, sketch::encode(drawn));
        CHECK(edited.conversions[0].copies && edited.conversions[0].members.size() == 4);
        auto revision = store.revision();
        setModel(edited);
        CHECK(store.revision() == revision + 1);
        CHECK(supports().map() == edited.map());
        auto check = [&](double height) {
            auto x = std::sqrt(.05 * .05 - height * height);
            auto solved = find(accepted(), target.id);
            point(solved, projectedVertex, 0, height);
            point(solved, p1, x, 0);
            point(solved, p2, x, height);
            point(solved, c1, 0, height);
            point(solved, q, x, .004);
            point(solved, r, 0, .004);
            near(solved.entity(ring).radius, .005, 1e-12);
            near(solved.entity(touching).radius, .004, 1e-12);
        };
        check(.03);

        // The converted members are read-only.
        auto blocked = [&](auto change) {
            auto copy = accepted();
            change(const_cast<sketch::Sketch &>(find(copy, target.id)));
            auto current = fields({{"model_supports", store.featureState(doc).value("supports")},
                                   {"sketches", store.sketches(doc)}});
            error("UnsupportedOperation",
                  [&] { model::editSupportedSketches(current, sketch::encode(copy)); });
        };
        blocked([&](sketch::Sketch &t) { t.entity(projectedVertex).point.x = .001; });
        blocked([&](sketch::Sketch &t) {
            std::erase_if(t.entities, [&](auto &e) { return e.id == projectedEdge; });
            std::erase_if(t.constraints,
                          [&](auto &c) { return c.a == projectedEdge || c.b == projectedEdge; });
        });
        blocked([&](sketch::Sketch &t) {
            std::erase_if(t.constraints, [&](auto &c) { return c.kind == "Fixed"; });
        });
        // A copy its conversion does not declare is refused by the rebuild.
        auto undeclared = edited;
        undeclared.conversions[0].copies = false;
        error("InvalidInput", [&] { setModel(undeclared); });
        CHECK(store.revision() == revision + 1);

        store.execute(command("Undo"));
        CHECK(find(accepted(), target.id).entities.size() == 4);
        store.execute(command("Redo"));
        check(.03);

        // Upstream: the box gets wider. The edge's token changes, but the box keeps its
        // topology, so the conversion's edge source follows the widened edge: the edit is
        // accepted in one revision and the relations hold on the new projection.
        auto wider = supports();
        auto widened = box(sketchId, featureId, .05, .03);
        wider.sketches[0] = widened.base.map();
        revision = store.revision();
        setModel(wider);
        CHECK(store.revision() == revision + 1);
        CHECK(supports().conversions[0].sources[0].topology == frontTopEdge(widened));
        // The explicit replacement stays available: inspection reports the followed source
        // and offers every edge.
        auto repair = [&](const model::SupportDefinition &m, int slot, QString token) {
            auto inspection = store.supportReferenceCandidates(doc, m.map(), conversion.id, slot);
            CHECK(inspection.value("state") == "Followed");
            CHECK(inspection.value("candidates").toArray() == QCborArray{token});
            QCborMap chosen;
            for (auto value : inspection.value("replacements").toArray())
                if (value.toMap().value("topology") == token)
                    chosen = value.toMap();
            CHECK(!chosen.empty());
            store.execute(command("ResolveSupportReference",
                                  fields({{"model", m.map()},
                                          {"owner", conversion.id},
                                          {"slot", slot},
                                          {"replacement", chosen},
                                          {"fingerprint", inspection.value("fingerprint")}})));
        };
        auto repaired = find(accepted(), target.id);
        near(sketch::length(repaired.entity(repaired.entity(projectedEdge).a).point,
                            repaired.entity(repaired.entity(projectedEdge).b).point),
             .05, 1e-12);
        check(.03);

        // Upstream: the box gets deeper. The vertex moves; replaced explicitly (the vertex
        // it would follow to), the drawn geometry follows it.
        auto deeper = supports();
        auto deepened = box(sketchId, featureId, .05, .035);
        deeper.sketches[0] = deepened.base.map();
        revision = store.revision();
        repair(deeper, 1, backTopVertex(deepened, .035));
        CHECK(store.revision() == revision + 1);
        check(.035);
        CHECK(find(accepted(), target.id).entity(projectedEdge).id == projectedEdge);
        CHECK(edgeStart == find(accepted(), target.id).entity(projectedEdge).a);

        // Saved and reopened with the version 2 conversion reader requirement.
        auto final = supports();
        auto sketches = store.sketches(doc);
        auto path = files.filePath("operands.cadproj");
        store.save(command("SaveProject"), path);
        store.close();
        store.open(path, "Saved");
        CHECK(supports().map() == final.map());
        CHECK(store.sketches(doc) == sketches);
        check(.035);
        {
            storage::Database database(path);
            CHECK(database.scalar("SELECT manifest FROM project_meta")
                      .toString()
                      .endsWith(";conversion-v2=1"));
        }
        store.close();
        auto downgraded = files.filePath("downgraded.cadproj");
        CHECK(QFile::copy(path, downgraded));
        {
            storage::Database database(downgraded);
            auto manifest = database.scalar("SELECT manifest FROM project_meta").toString();
            manifest.chop(QString(";conversion-v2=1").size());
            database.run("UPDATE project_meta SET manifest=?", {manifest});
        }
        error("IncompatibleSchema", [&] { store.inspect(downgraded); });
    });
}
