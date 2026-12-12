// CM8-6-A store contract: loft tangent lengths/direction vectors and feature-pattern skipped
// instances need the ;cm8-cm6-options=1 manifest (reader rank 26). Projects without them keep
// their older manifest; an older reader refuses projects with them; values survive save/reopen.
#include "ModelingFixture.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include "persistence/ProjectStore.hpp"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <numbers>

using namespace cad;
using namespace modeling_fixture;
using support_fixture::error;
using support_fixture::ref;

namespace {
const QString flag = ";cm8-cm6-options=1";

void mark(QTemporaryDir &root) {
    CHECK(root.isValid());
    QFile f(root.filePath(".cad-test-root"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("disposable\n");
}

double volume(const TopoDS_Shape &s) {
    GProp_GProps g;
    BRepGProp::VolumeProperties(s, g);
    return g.Mass() * 1e-9;
}

QCborMap section(const sketch::Sketch &s) {
    return fields({{"sketch", s.id}, {"mode", "AllClosed"}, {"regions", QCborArray{}}});
}

void storeContract() {
    QTemporaryDir root(QDir::tempPath() + "/cad-module9-cm8-cm6-store-XXXXXX"),
        files(QDir::tempPath() + "/cad-module9-cm8-cm6-store-files-XXXXXX");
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
                                                    {"name", "CM8-6-A options"},
                                                    {"units", "mm"}})));
    auto manifest = [&] {
        storage::Database db(store.workingPath(), true);
        return db.scalar("SELECT manifest FROM project_meta").toString();
    };
    // Plate with a boss patterned 3 x 1 along an edge, and a normal-to-section loft.
    sketch::Sketch plate;
    auto lines = plate.rectangle({0, 0}, {0.100, 0.040});
    sketch::Sketch boss;
    boss.name = "Boss";
    boss.frame.origin = {0, 0, 0.010};
    boss.circle(boss.point({0.015, 0.020}), 0.005);
    sketch::Sketch a, b;
    a.name = "LoftA";
    a.frame.origin = {0.300, 0, 0};
    a.circle(a.point({0, 0}), 0.020);
    b.name = "LoftB";
    b.frame.origin = {0.300, 0, 0.100};
    b.circle(b.point({0, 0}), 0.010);
    auto d = base({plate, boss, a, b});
    d.document = document;
    auto base = extrude(plate.id);
    auto stage = base.value("id").toString();
    auto seed = extrude(boss.id, "Add", body(stage));
    auto pattern =
        fields({{"version", 1},
                {"id", newId()},
                {"kind", "LinearPattern"},
                {"operation", "Add"},
                {"target", body(seed.value("id").toString(), stage)},
                {"seed_kind", "Feature"},
                {"seed", seed.value("id").toString()},
                {"direction1", fields({{"reference", ref(plate.id, "Curve", lines[0]).map()},
                                       {"spacing", 0.030},
                                       {"count", 3},
                                       {"reverse", false}})},
                {"direction2", QCborValue(nullptr)}});
    auto loft = fields({{"version", 1},
                        {"id", newId()},
                        {"kind", "Loft"},
                        {"output", "Solid"},
                        {"operation", "NewBody"},
                        {"target", QCborValue(nullptr)},
                        {"sections", QCborArray{section(a), section(b)}},
                        {"centerline", QCborValue(nullptr)},
                        {"guides", QCborArray{}},
                        {"connectors", QCborArray{}},
                        {"start_condition", "NormalToSection"},
                        {"end_condition", "NormalToSection"},
                        {"thin", fields({{"mode", "Solid"}})}});
    auto set = [&](QCborArray intents) {
        store.execute(
            command("SetModelSupports", fields({{"model", d.map()}, {"intents", intents}})));
    };
    // Without the new keys (end conditions alone are not new): no flag.
    set({base, seed, pattern, loft});
    CHECK(!manifest().contains(flag));
    const double bossVolume = std::numbers::pi * 0.005 * 0.005 * 0.010;
    auto bossCount = [&] {
        auto part = store.evaluatePart(document);
        for (const auto &body : part.bodies) {
            const double v = volume(body.shape), plateVolume = 0.100 * 0.040 * 0.010;
            if (v > plateVolume - 1e-12 && v < plateVolume + 4 * bossVolume)
                return (v - plateVolume) / bossVolume;
        }
        return -1.0;
    };
    CHECK(std::abs(bossCount() - 3) < 1e-6);
    auto legacy = files.filePath("legacy.cadproj");
    store.save(command("SaveProject"), legacy);

    // A skipped instance and a tangent length raise the manifest to rank 26.
    pattern.insert(QStringLiteral("skip"), QCborArray{"1/0"});
    loft.insert(QStringLiteral("start_length"), 0.5);
    set({base, seed, pattern, loft});
    CHECK(manifest().endsWith(";hole-catalog-v2=1" + flag));
    CHECK(std::abs(bossCount() - 2) < 1e-6);
    auto saved = files.filePath("options.cadproj");
    store.save(command("SaveProject"), saved);
    store.close();
    store.open(saved, "Saved");
    CHECK(std::abs(bossCount() - 2) < 1e-6);
    auto intents =
        store.featureState(document).value("modeling").toMap().value("intents").toArray();
    CHECK(intents[2].toMap().value("skip").toArray() == QCborArray{"1/0"});
    CHECK(intents[3].toMap().value("start_length").toDouble() == 0.5);
    store.close();

    // An older reader (rank 25 manifest) refuses the project.
    auto forged = files.filePath("forged.cadproj");
    CHECK(QFile::copy(saved, forged));
    {
        storage::Database db(forged);
        auto m = db.scalar("SELECT manifest FROM project_meta").toString();
        db.run("UPDATE project_meta SET manifest=?", {m.section(flag, 0, 0)});
    }
    error("IncompatibleSchema", [&] { store.open(forged, "Saved"); });
    // The project without the options still opens with its older manifest.
    store.open(legacy, "Saved");
    CHECK(std::abs(bossCount() - 3) < 1e-6);
    {
        storage::Database db(store.workingPath(), true);
        CHECK(!db.scalar("SELECT manifest FROM project_meta").toString().contains(flag));
    }
    store.close();
    puts("cm8 cm6 store contract verified");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        storeContract();
        puts("PASS: cm8 cm6 store");
        return 0;
    } catch (const std::exception &e) {
        fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
