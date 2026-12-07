// SolidWorks-parity SP-R: the rollback bar over the whole FeatureManager history. Sketches,
// curves and datums below the bar are rolled back with the features, through the real
// project store in marked disposable roots.
#include "../module4/Fixture.hpp"
#include "PartFixture.hpp"
#include "geometry/occt/Supports.hpp"
#include "model/Rollback.hpp"
#include <QCoreApplication>
#include <numbers>
using support_fixture::error;
namespace {
using namespace part_fixture;
QCborMap record(const model::PartRollback &r) {
    return part_fixture::record(r.supports, r.intents);
}
QSet<QString> rolledRows(const QCborMap &d) {
    return rows(d, [](const model::HistoryItem &item) { return item.rolledBack; });
}
void rolling() {
    Fixture f;
    auto part = part_fixture::record(f.supports, f.intents());
    // Datums, then the features with their profile sketches, then the unused sketch.
    CHECK(model::rollbackRows(part) ==
          QStringList({f.p0.id, f.p1.id, f.bossId, f.cutId, f.top.id}));
    CHECK(model::rollbackPosition(part).isEmpty() && rolledRows(part).isEmpty());

    // Roll back to the cut: its sketch and the later sketch go below the bar.
    auto cut = model::rollPart(part, f.cutId);
    CHECK(cut.supports.rolled_back == QStringList({f.hole.id, f.top.id}));
    CHECK(flagged(cut.intents, "rolled_back") == QSet<QString>({f.cutId}));
    auto atCut = record(cut);
    CHECK(model::rollbackPosition(atCut) == f.cutId);
    CHECK(topRows(atCut) ==
          QStringList({f.p0.id, f.p1.id, f.bossId, f.cutId + "*", f.top.id + "*"}));
    CHECK(rolledRows(atCut) == QSet<QString>({f.cutId, f.hole.id, f.top.id}));

    // Roll back to a datum: everything after it, features included.
    auto datum = model::rollPart(part, f.p1.id);
    CHECK(set(datum.supports.rolled_back) ==
          QSet<QString>({f.p1.id, f.plate.id, f.hole.id, f.top.id}));
    CHECK(flagged(datum.intents, "rolled_back") == QSet<QString>({f.bossId, f.cutId}));
    CHECK(model::rollbackPosition(record(datum)) == f.p1.id);
    // A nested profile sketch stands for the feature it is under.
    auto nested = model::rollPart(part, f.plate.id), boss = model::rollPart(part, f.bossId);
    CHECK(nested.intents == boss.intents && nested.supports.map() == boss.supports.map());
    // Roll to End clears every row.
    auto end = model::rollPart(record(datum), {});
    CHECK(end.supports.rolled_back.isEmpty() && end.intents == f.intents());

    // A sketch made while the bar is up is above it. Rolled to the end, unused sketches
    // follow the features in creation order.
    sketch::Sketch late;
    late.rectangle({.02, .02}, {.03, .025});
    auto withLate = cut.supports;
    withLate.sketches = sketch::encode({f.plate, f.hole, f.top, late});
    withLate.sequence();
    auto lateRecord = part_fixture::record(withLate, cut.intents);
    CHECK(topRows(lateRecord) ==
          QStringList({f.p0.id, f.p1.id, f.bossId, late.id, f.cutId + "*", f.top.id + "*"}));
    CHECK(model::rollbackPosition(lateRecord) == f.cutId);
    CHECK(topRows(record(model::rollPart(lateRecord, {}))) ==
          QStringList({f.p0.id, f.p1.id, f.bossId, f.cutId, f.top.id, late.id}));

    // The outputs of one datum roll back together.
    Fixture pattern;
    pattern.supports.datums[1].parameters.insert(QStringLiteral("count"), 2);
    pattern.supports.sequence();
    auto outputs = pattern.supports.datums[1].outputs();
    auto patterned = part_fixture::record(pattern.supports, pattern.intents());
    auto second = model::rollPart(patterned, outputs[1]);
    CHECK(second.supports.rolled_back.contains(pattern.p1.id));
    CHECK(model::rollbackPosition(record(second)) == outputs[0]);

    // History (Module 5) features cannot be rolled back; a later sketch can.
    fixture4::B1 b;
    model::SupportDefinition legacy;
    legacy.sketches = b.sketches();
    legacy.features = features::encode({b.base});
    legacy.sequence();
    auto legacyPart = part_fixture::record(legacy, {});
    error("UnsupportedOperation", [&] { model::rollPart(legacyPart, b.base.id); });
    CHECK(model::rollPart(legacyPart, b.cut.id).supports.rolled_back == QStringList({b.cut.id}));
    error("ReferenceMissing", [&] { model::rollPart(part, newId()); });
}
// The stored list: written only when used, validated, and pruned with removed supports.
void encoding() {
    Fixture f;
    auto d = f.supports;
    d.rolled_back = {f.top.id};
    auto map = d.map();
    CHECK(map.value("rolled_back").toArray() == QCborArray({f.top.id}));
    CHECK(!f.supports.map().contains(QStringLiteral("rolled_back")));
    CHECK(model::SupportDefinition::parse(map).nodeRolledBack(f.top.id));
    for (auto bad : {QCborValue(QCborArray{}), QCborValue(QCborArray{newId()}),
                     QCborValue(QCborArray{f.top.id, f.top.id}), QCborValue(true)}) {
        auto m = map;
        m.insert(QStringLiteral("rolled_back"), bad);
        rejects([&] { model::SupportDefinition::parse(m); });
    }
    auto removed = d;
    removed.sketches = sketch::encode({f.plate, f.hole});
    removed.attachments = {attach(f.hole.id, f.p0.id)};
    removed.history.removeAll(f.top.id);
    removed.sequence();
    CHECK(removed.rolled_back.isEmpty());
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        rolling();
        encoding();
        Store s("rollback");
        Fixture f(s.document);
        const double cutVolume = Fixture::plateVolume - std::numbers::pi * .003 * .003 * .01;
        s.commit(f.supports, f.intents());
        near(s.volume(), cutVolume, 1e-12);
        auto plain = s.files.filePath("plain.cadproj");
        s.store.save(s.command("SaveProject"), plain);
        CHECK(!manifest(plain).contains(";support-rollback=1"));

        // Roll back to the cut: the hole sketch and the sketch on P1 are not rebuilt.
        auto cut = model::rollPart(s.current(), f.cutId);
        s.commit(cut.supports, cut.intents);
        near(s.volume(), Fixture::plateVolume, 1e-12);
        CHECK(s.stored().rolled_back == QStringList({f.hole.id, f.top.id}));
        CHECK(model::rollbackPosition(s.current()) == f.cutId);
        // Roll back to P1: the boss goes too, and P1 has no geometry.
        auto datum = model::rollPart(s.current(), f.p1.id);
        s.commit(datum.supports, datum.intents);
        CHECK(s.volume() == 0.);
        auto scene = geometry::evaluateSupports(s.stored());
        CHECK(scene.planes.contains(f.p0.id) && !scene.planes.contains(f.p1.id));
        // The worker refuses a model where something above the bar uses a rolled-back row.
        auto revision = s.store.revision();
        auto broken = f.supports;
        broken.rolled_back = {f.plate.id};
        rejects([&] { s.commit(broken, f.intents()); });
        CHECK(s.store.revision() == revision);

        // The bar is saved with the part and needs reader rank 19.
        auto file = s.files.filePath("rolled.cadproj");
        s.store.save(s.command("SaveProject"), file);
        CHECK(manifest(file).contains(";support-suppression=1;support-rollback=1"));
        s.store.close();
        s.store.open(file, "Saved");
        CHECK(model::rollbackPosition(s.current()) == f.p1.id);
        CHECK(s.volume() == 0.);
        // Roll to End rebuilds everything.
        auto end = model::rollPart(s.current(), {});
        s.commit(end.supports, end.intents);
        near(s.volume(), cutVolume, 1e-12);
        CHECK(s.stored().rolled_back.isEmpty() && rolledRows(s.current()).isEmpty());
        s.store.close();
        {
            storage::Database db(file);
            auto value = db.scalar("SELECT manifest FROM project_meta").toString();
            db.run("UPDATE project_meta SET manifest=?", {value.remove(";support-rollback=1")});
        }
        error("IncompatibleSchema", [&] { s.store.open(file, "Saved"); });
    });
}
