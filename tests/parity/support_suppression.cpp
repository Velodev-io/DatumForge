// SolidWorks-parity SP-Q: Suppress/Unsuppress for sketches, curves and datums, with their
// parents and children across supports and modeling features, through the real project
// store in marked disposable roots.
#include "PartFixture.hpp"
#include "geometry/occt/Supports.hpp"
#include "model/DerivedCurve.hpp"
#include "model/SupportSuppression.hpp"
#include <QCoreApplication>
#include <numbers>
using support_fixture::error;
namespace {
using namespace part_fixture;
using part_fixture::record;
QCborMap record(const model::PartSuppression &s) {
    return record(s.supports, s.intents);
}
QSet<QString> offIntents(const QCborArray &intents) {
    return flagged(intents);
}
QSet<QString> suppressedRows(const QCborMap &d) {
    return rows(d, [](const model::HistoryItem &item) { return item.suppressed; });
}
// Parent/child closure on definitions alone.
void closure() {
    Fixture f;
    auto part = record(f.supports, f.intents());
    CHECK(suppressedRows(part).isEmpty());

    // A datum takes the sketches on it, datums placed on it, their sketches and the features
    // using those sketches.
    auto datum = model::suppressPart(part, {f.p0.id});
    CHECK(set(datum.supports.suppressed) == QSet<QString>({f.p0.id, f.hole.id, f.p1.id, f.top.id}));
    CHECK(offIntents(datum.intents) == QSet<QString>({f.cutId}));
    CHECK(set(datum.added) == QSet<QString>({f.hole.id, f.p1.id, f.top.id, f.cutId}));
    CHECK(suppressedRows(record(datum)) ==
          QSet<QString>({f.p0.id, f.hole.id, f.p1.id, f.top.id, f.cutId}));
    // Unsuppress brings back the parents it needs only.
    auto back = model::unsuppressPart(record(datum), {f.top.id});
    CHECK(set(back.supports.suppressed) == QSet<QString>({f.hole.id}));
    CHECK(offIntents(back.intents) == QSet<QString>({f.cutId}));
    CHECK(set(back.added) == QSet<QString>({f.p1.id, f.p0.id}));
    // With dependents, every child returns.
    auto all = model::unsuppressPart(record(datum), {f.p0.id}, true);
    CHECK(all.supports.suppressed.isEmpty() && offIntents(all.intents).isEmpty());
    CHECK(all.intents == f.intents());
    // A datum output stands for its datum.
    CHECK(model::suppressPart(part, {f.p1.id}).supports.suppressed ==
          QStringList({f.p1.id, f.top.id}));

    // A profile sketch takes its feature and the features on that body.
    auto profile = model::suppressPart(part, {f.plate.id});
    CHECK(profile.supports.suppressed == QStringList({f.plate.id}));
    CHECK(offIntents(profile.intents) == QSet<QString>({f.bossId, f.cutId}));
    CHECK(set(profile.added) == QSet<QString>({f.bossId, f.cutId}));
    // Unsuppressing a feature brings back its parents, sketches included.
    auto feature = model::unsuppressPart(record(profile), {f.cutId});
    CHECK(feature.supports.suppressed.isEmpty() && offIntents(feature.intents).isEmpty());
    CHECK(set(feature.added) == QSet<QString>({f.bossId, f.plate.id}));
    // Unsuppress leaves the children suppressed; with dependents they return.
    auto alone = model::unsuppressPart(record(profile), {f.plate.id});
    CHECK(alone.supports.suppressed.isEmpty() &&
          offIntents(alone.intents) == QSet<QString>({f.bossId, f.cutId}) && alone.added.isEmpty());
    auto children = model::unsuppressPart(record(profile), {f.plate.id}, true);
    CHECK(children.supports.suppressed.isEmpty() && offIntents(children.intents).isEmpty());

    // A feature takes the curves built on its faces (SolidWorks children), and unsuppressing
    // such a curve brings the feature back.
    model::DerivedCurve wrap;
    wrap.kind = "SketchOnFaces";
    model::SketchOnFacesDefinition onFaces;
    onFaces.sketch = ref(f.top.id, "Object");
    auto face = ref(f.bossId, "Face");
    face.topology = "face/" + QString(64, 'a');
    onFaces.faces = {face};
    onFaces.mode = "NormalToFace";
    onFaces.branch.index = 0;
    onFaces.branch.token = "branch/0";
    wrap.sketchOnFaces = onFaces;
    auto curved = f.supports;
    curved.derived_curves = model::encodeDerivedCurves({wrap});
    curved.sequence();
    auto withCurve = record(curved, f.intents());
    auto bossOff = model::suppressPart(withCurve, {f.bossId});
    CHECK(bossOff.supports.suppressed == QStringList({wrap.id}));
    CHECK(offIntents(bossOff.intents) == QSet<QString>({f.bossId, f.cutId}));
    auto curveBack = model::unsuppressPart(record(bossOff), {wrap.id});
    CHECK(curveBack.supports.suppressed.isEmpty());
    CHECK(offIntents(curveBack.intents) == QSet<QString>({f.cutId}));
    // Suppressing the curve's sketch takes the curve, not the feature.
    auto sketchOff = model::suppressPart(withCurve, {f.top.id});
    CHECK(set(sketchOff.supports.suppressed) == QSet<QString>({f.top.id, wrap.id}) &&
          offIntents(sketchOff.intents).isEmpty());

    error("ReferenceMissing", [&] { model::suppressPart(part, {newId()}); });
}
// The stored list: written only when used, validated, and pruned with removed supports.
void encoding() {
    Fixture f;
    CHECK(!f.supports.map().contains(QStringLiteral("suppressed")));
    auto d = f.supports;
    d.suppressed = {f.top.id};
    auto map = d.map();
    CHECK(map.value("suppressed").toArray() == QCborArray({f.top.id}));
    CHECK(model::SupportDefinition::parse(map).suppressed == QStringList({f.top.id}));
    CHECK(model::SupportDefinition::parse(map).nodeSuppressed(f.top.id));
    // A datum is suppressed by its definition id; a conversion or feature id is refused.
    for (auto bad : {QCborValue(QCborArray{}), QCborValue(QCborArray{newId()}),
                     QCborValue(QCborArray{f.top.id, f.top.id}), QCborValue(QCborArray{3}),
                     QCborValue(f.top.id)}) {
        auto m = map;
        m.insert(QStringLiteral("suppressed"), bad);
        rejects([&] { model::SupportDefinition::parse(m); });
    }
    error("ReferenceMissing", [&] {
        auto m = map;
        m.insert(QStringLiteral("suppressed"), QCborArray{f.bossId});
        model::SupportDefinition::parse(m);
    });
    // Removing the sketch (its attachment too) removes it from the list.
    auto removed = d;
    removed.sketches = sketch::encode({f.plate, f.hole});
    removed.attachments = {attach(f.hole.id, f.p0.id)};
    removed.history.removeAll(f.top.id);
    removed.sequence();
    CHECK(removed.suppressed.isEmpty());
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        closure();
        encoding();
        Store s("supports");
        Fixture f(s.document);
        auto &store = s.store;
        auto &files = s.files;
        const double plateVolume = Fixture::plateVolume,
                     cutVolume = plateVolume - std::numbers::pi * .003 * .003 * .01;
        auto command = [&](QString name) { return s.command(name); };
        auto commit = [&](const model::SupportDefinition &supports, const QCborArray &intents) {
            s.commit(supports, intents);
        };
        auto volume = [&] { return s.volume(); };
        auto current = [&] { return s.current(); };
        auto stored = [&] { return s.stored(); };
        commit(f.supports, f.intents());
        near(volume(), cutVolume, 1e-12);
        auto plain = files.filePath("plain.cadproj");
        store.save(command("SaveProject"), plain);
        CHECK(!manifest(plain).contains(";support-suppression=1"));

        // Suppress P0: the hole sketch, P1, the sketch on it and the cut go with it.
        auto datum = model::suppressPart(current(), {f.p0.id});
        commit(datum.supports, datum.intents);
        near(volume(), plateVolume, 1e-12);
        CHECK(set(stored().suppressed) == QSet<QString>({f.p0.id, f.hole.id, f.p1.id, f.top.id}));
        CHECK(suppressedRows(current()) ==
              QSet<QString>({f.p0.id, f.hole.id, f.p1.id, f.top.id, f.cutId}));
        // Suppressed datums and sketches are not rebuilt.
        auto scene = geometry::evaluateSupports(stored());
        CHECK(!scene.planes.contains(f.p0.id) && !scene.planes.contains(f.p1.id));
        // The worker refuses anything that still uses a suppressed support.
        auto revision = store.revision();
        auto broken = f.supports;
        broken.suppressed = {f.p0.id};
        rejects([&] { commit(broken, f.intents()); });
        auto profile = f.supports;
        profile.suppressed = {f.plate.id};
        rejects([&] { commit(profile, f.intents()); });
        CHECK(store.revision() == revision);

        // Saved suppression needs the support-suppression reader (rank 18).
        auto file = files.filePath("suppressed.cadproj");
        store.save(command("SaveProject"), file);
        CHECK(manifest(file).contains(";feature-names=1;support-suppression=1"));
        store.close();
        store.open(file, "Saved");
        CHECK(set(stored().suppressed) == QSet<QString>({f.p0.id, f.hole.id, f.p1.id, f.top.id}));
        near(volume(), plateVolume, 1e-12);

        // Unsuppress with Dependents restores the part.
        auto all = model::unsuppressPart(current(), {f.p0.id}, true);
        commit(all.supports, all.intents);
        near(volume(), cutVolume, 1e-12);
        CHECK(stored().suppressed.isEmpty() && suppressedRows(current()).isEmpty());
        store.close();
        {
            storage::Database db(file);
            auto manifestValue = db.scalar("SELECT manifest FROM project_meta").toString();
            db.run("UPDATE project_meta SET manifest=?",
                   {manifestValue.remove(";support-suppression=1")});
        }
        error("IncompatibleSchema", [&] { store.open(file, "Saved"); });
    });
}
