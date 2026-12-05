// SolidWorks-parity SP-Q: Suppress/Unsuppress for sketches, curves and datums, with their
// parents and children across supports and modeling features, through the real project
// store in marked disposable roots.
#include "../core_modeling/ModelingFixture.hpp"
#include "geometry/occt/Supports.hpp"
#include "model/DerivedCurve.hpp"
#include "model/History.hpp"
#include "model/SupportSuppression.hpp"
#include "persistence/ProjectStore.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <functional>
#include <numbers>
using namespace cad;
using namespace modeling_fixture;
using support_fixture::error;
using support_fixture::ref;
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
QCborMap record(const model::SupportDefinition &support, const QCborArray &intents,
                const QCborArray &provenance = {}) {
    return fields(
        {{"type", "Part"},
         {"sketches", support.sketches},
         {"features", QCborArray{}},
         {"model_supports", support.map()},
         {"modeling", fields({{"version", 1}, {"intents", intents}, {"provenance", provenance}})}});
}
QCborMap record(const model::PartSuppression &s) {
    return record(s.supports, s.intents);
}
QSet<QString> set(const QStringList &ids) {
    return {ids.begin(), ids.end()};
}
QSet<QString> offIntents(const QCborArray &intents) {
    QSet<QString> out;
    for (auto v : intents)
        if (v.toMap().value("suppressed").toBool())
            out.insert(v.toMap().value("id").toString());
    return out;
}
// Ids of the FeatureManager rows shown suppressed, nested rows included.
QSet<QString> suppressedRows(const QCborMap &d) {
    QSet<QString> out;
    std::function<void(const std::vector<model::HistoryItem> &)> scan =
        [&](const std::vector<model::HistoryItem> &items) {
            for (auto &item : items) {
                if (item.suppressed)
                    out.insert(item.id);
                scan(item.children);
            }
        };
    scan(model::partHistory(d));
    return out;
}
model::Datum principal(const QString &plane) {
    model::Datum d;
    d.kind = "DatumPlane";
    d.mode = "Principal";
    d.parameters = fields({{"plane", plane}});
    return d;
}
model::Datum offset(const QString &from, double distance) {
    model::Datum d;
    d.kind = "DatumPlane";
    d.mode = "Offset";
    d.parameters = fields({{"distance", distance}, {"count", 1}});
    d.references = {ref(from, "Plane")};
    return d;
}
model::Attachment attach(const QString &sketch, const QString &plane) {
    model::Attachment a;
    a.sketch = sketch;
    a.reference = ref(plane, "Plane");
    return a;
}
// The part: a plate boss, a hole cut through it from a sketch on datum P0 (the XY plane),
// datum P1 offset from P0 and a sketch on P1 that nothing uses.
struct Fixture {
    sketch::Sketch plate, hole, top;
    model::Datum p0 = principal("XY"), p1;
    model::SupportDefinition supports;
    QCborMap boss, cut;
    QString bossId, cutId;
    explicit Fixture(const QString &document = "Self") {
        plate.rectangle({0, 0}, {.04, .03});
        hole.circle(hole.point({.01, .01}), .003);
        top.rectangle({.005, .005}, {.015, .01});
        p1 = offset(p0.id, .02);
        supports.document = document;
        supports.sketches = sketch::encode({plate, hole, top});
        supports.datums = {p0, p1};
        supports.attachments = {attach(hole.id, p0.id), attach(top.id, p1.id)};
        supports.sequence();
        boss = extrude(plate.id);
        bossId = boss.value("id").toString();
        cut = extrude(hole.id, "Cut", body(bossId));
        cut.insert(QStringLiteral("direction1"),
                   fields({{"mode", "ThroughAll"}, {"draft", blind().value("draft")}}));
        cutId = cut.value("id").toString();
    }
    QCborArray intents() const {
        return {boss, cut};
    }
};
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
        QTemporaryDir root(QDir::tempPath() + "/cad-module9-parity-supports-XXXXXX"),
            files(QDir::tempPath() + "/cad-module9-parity-supports-saved-XXXXXX");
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
                                                        {"name", "Supports"},
                                                        {"units", "mm"}})));
        Fixture f(document);
        const double plateVolume = .04 * .03 * .01,
                     cutVolume = plateVolume - std::numbers::pi * .003 * .003 * .01;
        auto commit = [&](const model::SupportDefinition &supports, const QCborArray &intents) {
            store.execute(command("SetModelSupports",
                                  fields({{"model", supports.map()}, {"intents", intents}})));
        };
        auto volume = [&] {
            auto part = store.evaluatePart(document);
            return part.bodies.empty() ? 0. : part.measure(0).value("volume_m3").toDouble();
        };
        // The accepted part as the UI sees it.
        auto current = [&] {
            auto state = store.featureState(document);
            auto supports = model::SupportDefinition::parse(state.value("supports").toMap());
            auto modeling = state.value("modeling").toMap();
            return record(supports, modeling.value("intents").toArray(),
                          modeling.value("provenance").toArray());
        };
        auto stored = [&] {
            return model::SupportDefinition::parse(
                store.featureState(document).value("supports").toMap());
        };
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
