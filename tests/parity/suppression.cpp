// SolidWorks-parity SP-I: Suppress/Unsuppress/Delete for CM5+ modeling intents, through the
// real project store in marked disposable roots.
#include "../core_modeling/ModelingFixture.hpp"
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
        store.close();
    });
}
