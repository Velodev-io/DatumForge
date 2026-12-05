// SolidWorks-parity SP-I: Suppress/Unsuppress/Delete for CM5+ modeling intents, through the
// real project store in marked disposable roots.
#include "../core_modeling/ModelingFixture.hpp"
#include "features/IntentEdits.hpp"
#include "persistence/ProjectStore.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <numbers>
using namespace cad;
using namespace modeling_fixture;
using support_fixture::error;
namespace {
void mark(QTemporaryDir &root) {
    CHECK(root.isValid());
    QFile f(root.filePath(".cad-test-root"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("disposable\n");
}
QString manifest(const QString &path) {
    storage::Database db(path);
    return db.scalar("SELECT manifest FROM project_meta").toString();
}
void intentEncoding() {
    sketch::Sketch s;
    s.rectangle({0, 0}, {.02, .01});
    auto boss = extrude(s.id);
    auto active = features::ModelingIntent::parse(boss);
    CHECK(!active.suppressed() && active.map() == boss);
    auto suppressed = features::ModelingIntent::withSuppression(boss, true);
    CHECK(suppressed.value("version").toInteger() == 2 && suppressed.value("suppressed").toBool());
    CHECK(features::ModelingIntent::parse(suppressed).suppressed());
    CHECK(features::ModelingIntent::withSuppression(suppressed, false) == boss);
    // Version 2 means suppressed; version 1 has no suppression key.
    auto notSuppressed = suppressed;
    notSuppressed.insert(QStringLiteral("suppressed"), false);
    error("IncompatibleSchema", [&] { features::ModelingIntent::parse(notSuppressed); });
    auto missing = suppressed;
    missing.remove(QStringLiteral("suppressed"));
    error("IncompatibleSchema", [&] { features::ModelingIntent::parse(missing); });
    auto keyed = boss;
    keyed.insert(QStringLiteral("suppressed"), true);
    rejects([&] { features::ModelingIntent::parse(keyed); });
    // SP-K: rolled back (below the rollback bar), alone or together with suppressed.
    auto rolled = features::ModelingIntent::withRollback(boss, true);
    CHECK(rolled.value("version").toInteger() == 2 && rolled.value("rolled_back").toBool() &&
          !rolled.contains(QStringLiteral("suppressed")));
    auto parsed = features::ModelingIntent::parse(rolled);
    CHECK(parsed.rolledBack() && !parsed.suppressed());
    auto both = features::ModelingIntent::withSuppression(rolled, true);
    CHECK(features::ModelingIntent::parse(both).rolledBack() &&
          features::ModelingIntent::parse(both).suppressed());
    CHECK(features::ModelingIntent::withRollback(both, false) == suppressed);
    CHECK(features::ModelingIntent::withSuppression(both, false) == rolled);
    auto falseRoll = rolled;
    falseRoll.insert(QStringLiteral("rolled_back"), false);
    error("IncompatibleSchema", [&] { features::ModelingIntent::parse(falseRoll); });
    auto keyedRoll = boss;
    keyedRoll.insert(QStringLiteral("rolled_back"), true);
    rejects([&] { features::ModelingIntent::parse(keyedRoll); });
    // The bar position is the first rolled-back intent.
    auto second = extrude(s.id);
    auto bar = features::rollIntents({boss, second}, second.value("id").toString());
    CHECK(!bar[0].toMap().contains(QStringLiteral("rolled_back")) &&
          bar[1].toMap().value("rolled_back").toBool());
    CHECK(features::rollbackPosition(bar) == second.value("id").toString());
    CHECK(features::rollIntents(bar, {}) == QCborArray({boss, second}));
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        intentEncoding();
        QTemporaryDir root(QDir::tempPath() + "/cad-module9-parity-suppression-XXXXXX"),
            files(QDir::tempPath() + "/cad-module9-parity-suppression-saved-XXXXXX");
        mark(root);
        mark(files);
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
                                                        {"name", "Suppression"},
                                                        {"units", "mm"}})));
        sketch::Sketch plate, hole;
        plate.rectangle({0, 0}, {.04, .03});
        hole.circle(hole.point({.01, .01}), .003);
        auto d = base({plate, hole});
        d.document = document;
        auto boss = extrude(plate.id);
        auto cut = extrude(hole.id, "Cut", body(boss.value("id").toString()));
        cut.insert(QStringLiteral("direction1"),
                   fields({{"mode", "ThroughAll"}, {"draft", blind().value("draft")}}));
        const double plateVolume = .04 * .03 * .01,
                     cutVolume = plateVolume - std::numbers::pi * .003 * .003 * .01;
        auto set = [&](QCborArray intents) {
            store.execute(
                command("SetModelSupports", fields({{"model", d.map()}, {"intents", intents}})));
        };
        auto volume = [&] {
            auto part = store.evaluatePart(document);
            return part.bodies.empty() ? 0. : part.measure(0).value("volume_m3").toDouble();
        };
        auto intents = [&] {
            return store.featureState(document)
                .value("modeling")
                .toMap()
                .value("intents")
                .toArray();
        };
        set({boss, cut});
        near(volume(), cutVolume, 1e-12);
        auto plain = files.filePath("plain.cadproj");
        store.save(command("SaveProject"), plain);
        CHECK(!manifest(plain).contains(";intent-suppression=1"));

        // Suppress the cut: the plate is whole again, the cut stays in history.
        auto suppressedCut = features::ModelingIntent::withSuppression(cut, true);
        set({boss, suppressedCut});
        near(volume(), plateVolume, 1e-12);
        CHECK(intents() == QCborArray({boss, suppressedCut}));
        auto provenance =
            store.featureState(document).value("modeling").toMap().value("provenance").toArray();
        CHECK(provenance.size() == 2);
        CHECK(provenance[1].toMap().value("outputs").toArray().size() == 1 &&
              provenance[1].toMap().value("history").toArray().empty());
        store.execute(command("Undo"));
        near(volume(), cutVolume, 1e-12);
        store.execute(command("Redo"));
        near(volume(), plateVolume, 1e-12);

        // Suppressing the boss alone would leave the cut without its target: refused.
        auto revision = store.revision();
        auto accepted = store.featureState(document);
        rejects([&] {
            set({features::ModelingIntent::withSuppression(boss, true),
                 features::ModelingIntent::withSuppression(cut, false)});
        });
        CHECK(store.revision() == revision && store.featureState(document) == accepted);
        // Suppressing the boss with its dependent cut leaves an empty part.
        set({features::ModelingIntent::withSuppression(boss, true), suppressedCut});
        CHECK(store.evaluatePart(document).bodies.empty());
        set({boss, suppressedCut});

        // A file holding suppressed intents requires the suppression reader.
        auto saved = files.filePath("suppressed.cadproj");
        store.save(command("SaveProject"), saved);
        CHECK(manifest(saved).contains(";intent-suppression=1"));
        store.close();
        store.open(saved, "Saved");
        near(volume(), plateVolume, 1e-12);
        CHECK(intents() == QCborArray({boss, suppressedCut}));
        store.close();
        {
            storage::Database db(saved);
            auto current = db.scalar("SELECT manifest FROM project_meta").toString();
            db.run("UPDATE project_meta SET manifest=?", {current.remove(";intent-suppression=1")});
        }
        error("IncompatibleSchema", [&] { store.open(saved, "Saved"); });

        // Delete: removing the cut keeps the plate; removing the boss under the cut is refused.
        auto copy = files.filePath("reopen.cadproj");
        CHECK(QFile::copy(plain, copy));
        store.open(copy, "Saved");
        set({boss});
        near(volume(), plateVolume, 1e-12);
        store.execute(command("Undo"));
        near(volume(), cutVolume, 1e-12);
        revision = store.revision();
        rejects([&] { set({cut}); });
        CHECK(store.revision() == revision);
        near(volume(), cutVolume, 1e-12);

        // SP-J parent/child. Chain: plate, hole cut, fillet on the hole's edge (a child of the
        // cut), second hole on the filleted body (only uses the body), fillet on an outer plate
        // edge picked on the second hole's stage (uses topology the second hole left as is).
        auto cutId = cut.value("id").toString(), bossId = boss.value("id").toString();
        // The longest edge of `stage` among those last changed by `producer`.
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
        sketch::Sketch second;
        second.circle(second.point({.03, .02}), .003);
        d = base({plate, hole, second});
        d.document = document;
        auto cut2 = extrude(second.id, "Cut", body(filletId, bossId));
        cut2.insert(QStringLiteral("direction1"),
                    fields({{"mode", "ThroughAll"}, {"draft", blind().value("draft")}}));
        auto cut2Id = cut2.value("id").toString();
        set({boss, cut, fillet, cut2});
        auto outer = filletOn(cut2Id, edgeOf(cut2Id, bossId));
        auto outerId = outer.value("id").toString();
        const QCborArray chain{boss, cut, fillet, cut2, outer};
        set(chain);
        auto acceptedProvenance = [&] {
            return store.featureState(document)
                .value("modeling")
                .toMap()
                .value("provenance")
                .toArray();
        };
        const auto made = acceptedProvenance();
        auto full = volume();
        auto suppressedIds = [&] {
            QStringList out;
            for (auto v : intents())
                if (features::ModelingIntent::parse(v.toMap()).suppressed())
                    out.append(v.toMap().value("id").toString());
            return out;
        };

        // Suppress the cut: its fillet follows; the second hole and the outer fillet stay.
        auto edit = features::suppressIntents(chain, made, {cutId});
        CHECK(edit.added == QStringList{filletId});
        set(edit.intents);
        CHECK(suppressedIds() == (QStringList{cutId, filletId}));
        CHECK(volume() > full);
        // Suppressing the second hole leaves the outer fillet: its edge is the plate's.
        auto hole2 = features::suppressIntents(chain, made, {cut2Id});
        CHECK(hole2.added.empty());
        set(hole2.intents);
        CHECK(suppressedIds() == QStringList{cut2Id});
        // Unsuppress the fillet: its suppressed parent comes back too.
        set(edit.intents);
        auto back = features::unsuppressIntents(edit.intents, acceptedProvenance(), {filletId});
        CHECK(back.added == QStringList{cutId} && back.intents == chain);
        set(back.intents);
        near(volume(), full, 1e-12);
        // Suppress the boss: everything depends on it. Unsuppress with dependents restores it.
        auto all = features::suppressIntents(chain, made, {bossId});
        CHECK(all.added == (QStringList{cutId, filletId, cut2Id, outerId}));
        set(all.intents);
        CHECK(store.evaluatePart(document).bodies.empty());
        auto only = features::unsuppressIntents(all.intents, acceptedProvenance(), {bossId});
        CHECK(only.added.empty());
        set(only.intents);
        near(volume(), plateVolume, 1e-12);
        auto restored =
            features::unsuppressIntents(all.intents, acceptedProvenance(), {bossId}, true);
        CHECK(restored.added == (QStringList{cutId, filletId, cut2Id, outerId}) &&
              restored.intents == chain);
        set(restored.intents);
        near(volume(), full, 1e-12);

        // Delete the cut without its children: the fillet would lose its edge; refused.
        auto keep = features::deleteIntents(chain, made, {cutId}, false);
        CHECK(keep.added == QStringList{filletId});
        revision = store.revision();
        rejects([&] { set(keep.intents); });
        CHECK(store.revision() == revision);
        // With children: the fillet goes and the second hole moves onto the plate.
        auto gone = features::deleteIntents(chain, made, {cutId}, true);
        CHECK(gone.added == QStringList{filletId} && gone.intents.size() == 3);
        CHECK(gone.intents[1].toMap().value("target").toMap() == body(bossId));
        set(gone.intents);
        CHECK(volume() > full);
        QStringList sketchIds;
        for (auto v : d.sketches)
            sketchIds.append(v.toMap().value("id").toString());
        CHECK(features::absorbedSketches(chain, gone.intents, sketchIds) == QStringList{hole.id});
        // Deleting the second hole needs no children: the outer fillet's body and edge move
        // to the stage before it.
        auto noHole2 = features::deleteIntents(chain, made, {cut2Id}, false);
        CHECK(noHole2.added.empty() && noHole2.intents.size() == 4);
        auto moved = noHole2.intents[3].toMap();
        CHECK(moved.value("target").toMap() == body(filletId, bossId) &&
              moved.value("edges").toArray()[0].toMap().value("object").toString() == filletId);
        set(noHole2.intents);
        CHECK(volume() > full);
        // SP-K rollback bar: features below the bar are not rebuilt and stay in history.
        const double secondHole = std::numbers::pi * .003 * .003 * .01;
        d = base({plate, hole, second});
        d.document = document;
        set({boss, cut});
        auto rolledCut = features::rollIntents({boss, cut}, cutId);
        set(rolledCut);
        near(volume(), plateVolume, 1e-12);
        auto rolledProvenance = acceptedProvenance();
        CHECK(rolledProvenance.size() == 2 &&
              rolledProvenance[1].toMap().value("outputs").toArray().empty() &&
              rolledProvenance[1].toMap().value("history").toArray().empty());
        // An active feature cannot follow a rolled-back one.
        revision = store.revision();
        rejects([&] { set({features::ModelingIntent::withRollback(boss, true), cut}); });
        CHECK(store.revision() == revision);
        // A new feature goes above the bar; rolling to the end rebuilds everything.
        auto above = extrude(second.id, "Cut", body(bossId));
        above.insert(QStringLiteral("direction1"),
                     fields({{"mode", "ThroughAll"}, {"draft", blind().value("draft")}}));
        auto inserted = features::insertIntent(rolledCut, above);
        CHECK(inserted.size() == 3 && inserted[1].toMap() == above);
        // The rolled-back cut now builds on the inserted feature's stage.
        CHECK(inserted[2].toMap().value("target").toMap() ==
              body(above.value("id").toString(), bossId));
        set(inserted);
        near(volume(), plateVolume - secondHole, 1e-12);
        set(features::rollIntents(intents(), {}));
        near(volume(), cutVolume - secondHole, 1e-12);
        // Without the move, rolling forward would leave the cut on a stale stage: refused.
        revision = store.revision();
        rejects([&] { set(features::rollIntents(QCborArray{boss, above, rolledCut[1]}, {})); });
        CHECK(store.revision() == revision);
        set(rolledCut);
        // Saved rollback needs the rollback reader (rank 16); an older manifest is refused.
        auto rolledFile = files.filePath("rolled.cadproj");
        store.save(command("SaveProject"), rolledFile);
        CHECK(manifest(rolledFile).contains(";rollback=1"));
        store.close();
        store.open(rolledFile, "Saved");
        near(volume(), plateVolume, 1e-12);
        CHECK(features::rollbackPosition(intents()) == cutId);
        store.close();
        {
            storage::Database db(rolledFile);
            auto current = db.scalar("SELECT manifest FROM project_meta").toString();
            db.run("UPDATE project_meta SET manifest=?", {current.remove(";rollback=1")});
        }
        error("IncompatibleSchema", [&] { store.open(rolledFile, "Saved"); });
    });
}
