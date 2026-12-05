// SolidWorks-parity SP-L: stored FeatureManager names and Rename for CM5+ modeling intents,
// through the real project store in marked disposable roots.
#include "../core_modeling/ModelingFixture.hpp"
#include "features/IntentEdits.hpp"
#include "model/History.hpp"
#include "persistence/ProjectStore.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <numbers>
using namespace cad;
using namespace modeling_fixture;
using features::ModelingIntent;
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
// A Part document record as the UI sees it.
QCborMap record(const model::SupportDefinition &support, const QCborArray &intents) {
    return fields({{"type", "Part"},
                   {"sketches", support.sketches},
                   {"features", QCborArray{}},
                   {"model_supports", support.map()},
                   {"modeling",
                    fields({{"version", 1}, {"intents", intents}, {"provenance", QCborArray{}}})}});
}
// Top-level modeling feature names in tree order.
QStringList intentNames(const QCborMap &d) {
    QStringList out;
    for (auto &item : model::partHistory(d))
        if (item.role == "Intent")
            out.append(item.name);
    return out;
}
void encoding() {
    sketch::Sketch s;
    s.rectangle({0, 0}, {.02, .01});
    auto boss = extrude(s.id);
    auto named = ModelingIntent::withName(boss, "Base plate");
    CHECK(named.value("version").toInteger() == 2 && named.value("name") == "Base plate" &&
          !named.contains(QStringLiteral("suppressed")) &&
          !named.contains(QStringLiteral("rolled_back")));
    CHECK(ModelingIntent::parse(named).name() == "Base plate");
    CHECK(ModelingIntent::withName(named, {}) == boss);
    // Suppress and rollback keep the name, and clearing them leaves it.
    auto both = ModelingIntent::withRollback(ModelingIntent::withSuppression(named, true), true);
    auto parsed = ModelingIntent::parse(both);
    CHECK(parsed.name() == "Base plate" && parsed.suppressed() && parsed.rolledBack());
    CHECK(ModelingIntent::withState(both, false, false) == named);
    CHECK(ModelingIntent::withName(both, {}) ==
          ModelingIntent::withRollback(ModelingIntent::withSuppression(boss, true), true));
    // Refused: empty, padded, longer than 128 bytes, or not text.
    for (auto bad : {QCborValue(""), QCborValue(" Plate"), QCborValue("Plate "),
                     QCborValue(QString(129, QChar('x'))), QCborValue(3)}) {
        auto m = named;
        m.insert(QStringLiteral("name"), bad);
        error("InvalidInput", [&] { ModelingIntent::parse(m); });
    }
    // A version 1 intent has no name key (older readers would refuse it).
    auto keyed = boss;
    keyed.insert(QStringLiteral("name"), "Plate");
    rejects([&] { ModelingIntent::parse(keyed); });
}
// SolidWorks names a feature once, in creation order: inserting or deleting other features
// never renumbers it.
void keepNames() {
    sketch::Sketch plate, a, b, c;
    plate.rectangle({0, 0}, {.06, .04});
    a.rectangle({.01, .01}, {.02, .02});
    b.rectangle({.03, .01}, {.04, .02});
    c.rectangle({.045, .01}, {.055, .02});
    auto support = base({plate, a, b, c});
    auto boss = extrude(plate.id);
    auto bossId = boss.value("id").toString();
    auto cut1 = extrude(a.id, "Cut", body(bossId));
    auto cut1Id = cut1.value("id").toString();
    auto cut2 = extrude(b.id, "Cut", body(cut1Id, bossId));
    auto cut2Id = cut2.value("id").toString();
    auto three = record(support, {boss, cut1, cut2});
    CHECK(intentNames(three) == QStringList({"Boss-Extrude1", "Cut-Extrude1", "Cut-Extrude2"}));
    CHECK(model::featureNames(three).value(cut2Id) == "Cut-Extrude2");
    CHECK(model::featureNames(three).value(a.id) == "Sketch2");

    // Appending at the end needs no stored name.
    CHECK(model::keepFeatureNames(record(support, {boss}), {boss, cut1},
                                  {{cut1Id, "Cut-Extrude1"}}) == QCborArray({boss, cut1}));
    // Delete Cut-Extrude1: Cut-Extrude2 keeps its name.
    auto moved = cut2;
    moved.insert(QStringLiteral("target"), body(bossId));
    auto deleted = model::keepFeatureNames(three, {boss, moved});
    CHECK(deleted[0].toMap() == boss);
    CHECK(ModelingIntent::parse(deleted[1].toMap()).name() == "Cut-Extrude2");
    CHECK(intentNames(record(support, deleted)) == QStringList({"Boss-Extrude1", "Cut-Extrude2"}));

    // Insert above the rollback bar: the new cut takes the next number and the rolled-back
    // cut keeps Cut-Extrude1.
    auto two = record(support, features::rollIntents({boss, cut1}, cut1Id));
    auto cut3 = extrude(c.id, "Cut", body(bossId));
    auto cut3Id = cut3.value("id").toString();
    auto next = model::nextFeatureName(two, "Extrude", "Cut");
    CHECK(next == "Cut-Extrude2");
    auto inserted = model::keepFeatureNames(
        two, features::insertIntent(features::rollIntents({boss, cut1}, cut1Id), cut3),
        {{cut3Id, next}});
    CHECK(intentNames(record(support, inserted)) ==
          QStringList({"Boss-Extrude1", "Cut-Extrude2", "Cut-Extrude1"}));
    CHECK(ModelingIntent::parse(inserted[2].toMap()).rolledBack());

    // Rename stores the name; renaming back to the tree-order name removes it again.
    auto renamed = model::keepFeatureNames(three, {boss, cut1, cut2}, {{cut1Id, "Window"}});
    CHECK(intentNames(record(support, renamed)) ==
          QStringList({"Boss-Extrude1", "Window", "Cut-Extrude2"}));
    CHECK(renamed[2].toMap() == cut2);
    auto back =
        model::keepFeatureNames(record(support, renamed), renamed, {{cut1Id, "Cut-Extrude1"}});
    CHECK(back == QCborArray({boss, cut1, cut2}));
    // A stored name is always shown, even one equal to the feature kind.
    auto kindNamed = QCborArray{boss, ModelingIntent::withName(cut1, "Extrude")};
    CHECK(intentNames(record(support, kindNamed)) == QStringList({"Boss-Extrude1", "Extrude"}));
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        encoding();
        keepNames();
        QTemporaryDir root(QDir::tempPath() + "/cad-module9-parity-names-XXXXXX"),
            files(QDir::tempPath() + "/cad-module9-parity-names-saved-XXXXXX");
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
                                                        {"name", "Names"},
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
        CHECK(!manifest(plain).contains(";feature-names=1"));

        // A name changes nothing in the rebuild and is kept with the other state.
        auto named = ModelingIntent::withName(cut, "Mounting hole");
        set({boss, named});
        near(volume(), cutVolume, 1e-12);
        CHECK(ModelingIntent::parse(intents()[1].toMap()).name() == "Mounting hole");
        set({boss, ModelingIntent::withSuppression(named, true)});
        near(volume(), plateVolume, 1e-12);
        CHECK(ModelingIntent::parse(intents()[1].toMap()).name() == "Mounting hole");
        set({boss, named});
        // The worker refuses an invalid name and the part is unchanged.
        auto revision = store.revision();
        auto blank = named;
        blank.insert(QStringLiteral("name"), " ");
        rejects([&] { set({boss, blank}); });
        CHECK(store.revision() == revision);

        // Saved names need the feature-name reader (rank 17); an older manifest is refused.
        auto namedFile = files.filePath("named.cadproj");
        store.save(command("SaveProject"), namedFile);
        CHECK(manifest(namedFile).contains(";rollback=1;feature-names=1"));
        store.close();
        store.open(namedFile, "Saved");
        CHECK(ModelingIntent::parse(intents()[1].toMap()).name() == "Mounting hole");
        near(volume(), cutVolume, 1e-12);
        store.close();
        {
            storage::Database db(namedFile);
            auto current = db.scalar("SELECT manifest FROM project_meta").toString();
            db.run("UPDATE project_meta SET manifest=?", {current.remove(";feature-names=1")});
        }
        error("IncompatibleSchema", [&] { store.open(namedFile, "Saved"); });
    });
}
