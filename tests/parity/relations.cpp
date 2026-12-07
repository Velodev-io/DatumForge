// SolidWorks-parity SP-M: Parent/Child Relationships for FeatureManager nodes, from stored
// definitions and the accepted kernel provenance of the real project store (marked
// disposable roots).
#include "model/Relations.hpp"
#include "../core_modeling/ModelingFixture.hpp"
#include "persistence/ProjectStore.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
using namespace cad;
using namespace modeling_fixture;
namespace {
void mark(QTemporaryDir &root) {
    CHECK(root.isValid());
    QFile f(root.filePath(".cad-test-root"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("disposable\n");
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        CHECK(model::parentChild(fields({{"type", "Assembly"}}), newId()).parents.empty());
        QTemporaryDir root(QDir::tempPath() + "/cad-module9-parity-relations-XXXXXX");
        mark(root);
        storage::ProjectStore store(root.path());
        auto project = newId(), document = newId();
        store.create(project);
        auto command = [&](QString name, QCborMap payload = QCborMap{}) {
            wire::Envelope e;
            e.command = name;
            e.context.project = project;
            e.context.document = document;
            e.revision = store.revision();
            e.payload = payload;
            return e;
        };
        store.execute(command("CreateDocument", fields({{"id", document},
                                                        {"properties_entity", newId()},
                                                        {"type", "Part"},
                                                        {"name", "Relations"},
                                                        {"units", "mm"}})));
        // SP-J's chain: plate, hole cut, fillet on the hole's edge, second hole on the
        // filleted body (uses only the body), fillet on an outer plate edge picked on the
        // second hole's stage. All sketches lie on the Front Plane.
        sketch::Sketch plate, hole, second;
        plate.rectangle({0, 0}, {.04, .03});
        hole.circle(hole.point({.01, .01}), .003);
        second.circle(second.point({.03, .02}), .003);
        auto d = base({plate, hole, second});
        d.document = document;
        auto boss = extrude(plate.id);
        auto bossId = boss.value("id").toString();
        auto through = fields({{"mode", "ThroughAll"}, {"draft", blind().value("draft")}});
        auto cut = extrude(hole.id, "Cut", body(bossId));
        cut.insert(QStringLiteral("direction1"), through);
        auto cutId = cut.value("id").toString();
        auto set = [&](QCborArray intents) {
            store.execute(
                command("SetModelSupports", fields({{"model", d.map()}, {"intents", intents}})));
        };
        set({boss, cut});
        auto edgeOf = [&](QString stage, QString producer) {
            auto r = support_fixture::ref(stage, "Edge");
            double longest = 0;
            for (auto v : store.evaluatePart(document).topology({}, true)) {
                auto e = v.toMap();
                auto token = e.value("token").toString();
                if (token.startsWith("edge/") && e.value("stage").toString() == producer &&
                    e.value("measure_si").toDouble() > longest) {
                    longest = e.value("measure_si").toDouble();
                    r.topology = token;
                }
            }
            CHECK(!r.topology.isEmpty());
            return r;
        };
        auto filletOn = [&](QString stage, domain::GeometryReference edge) {
            return fields({{"version", 1},
                           {"id", newId()},
                           {"kind", "Fillet"},
                           {"target", body(stage, bossId)},
                           {"method", "Constant"},
                           {"propagate_tangent", true},
                           {"radius", 0.0005},
                           {"edges", QCborArray{edge.map()}}});
        };
        auto fillet = filletOn(cutId, edgeOf(cutId, cutId));
        auto filletId = fillet.value("id").toString();
        auto cut2 = extrude(second.id, "Cut", body(filletId, bossId));
        cut2.insert(QStringLiteral("direction1"), through);
        auto cut2Id = cut2.value("id").toString();
        set({boss, cut, fillet, cut2});
        auto outer = filletOn(cut2Id, edgeOf(cut2Id, bossId));
        auto outerId = outer.value("id").toString();
        set({boss, cut, fillet, cut2, outer});

        auto record = fields({{"type", "Part"},
                              {"sketches", d.sketches},
                              {"features", QCborArray{}},
                              {"model_supports", d.map()},
                              {"modeling", store.featureState(document).value("modeling")}});
        CHECK(!record.value("modeling").toMap().value("provenance").toArray().empty());
        auto relations = [&](QString id) { return model::parentChild(record, id); };
        using List = QStringList;
        // The boss is built on its sketch and every later feature uses the body it created.
        CHECK(relations(bossId).parents == List({plate.id}));
        CHECK(relations(bossId).children == List({cutId, filletId, cut2Id, outerId}));
        // The cut uses the boss body and its sketch. Only the fillet on the hole's edge is
        // its child: the second hole uses only the body, and the outer fillet's edge comes
        // from the boss even though it was picked on a later stage.
        CHECK(relations(cutId).parents == List({bossId, hole.id}));
        CHECK(relations(cutId).children == List({filletId}));
        CHECK(relations(filletId).parents == List({bossId, cutId}));
        CHECK(relations(filletId).children.empty());
        CHECK(relations(cut2Id).parents == List({bossId, second.id}));
        CHECK(relations(outerId).parents == List({bossId}));
        // Sketches without a support lie on a principal plane.
        CHECK(relations(plate.id).parents == List({"principal/XY"}));
        CHECK(relations(plate.id).children == List({bossId}));
        CHECK(relations(hole.id).children == List({cutId}));
        CHECK(relations("principal/XY").parents.empty());
        CHECK(relations("principal/XY").children == List({plate.id, hole.id, second.id}));
        CHECK(relations("principal/YZ").children.empty());
        // Without provenance (a suppressed feature has none) the named stage is the parent.
        auto noProvenance = record;
        auto modeling = noProvenance.value("modeling").toMap();
        modeling.insert(QStringLiteral("provenance"), QCborArray{});
        noProvenance.insert(QStringLiteral("modeling"), modeling);
        CHECK(model::parentChild(noProvenance, outerId).parents == List({bossId, cut2Id}));
        store.close();
    });
}
