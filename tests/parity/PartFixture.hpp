#pragma once
// A Part with datums, attached sketches and modeling features, for the SP-Q (Suppress) and
// SP-R (rollback) store tests. Runs against marked disposable roots only.
#include "../core_modeling/ModelingFixture.hpp"
#include "model/History.hpp"
#include "persistence/ProjectStore.hpp"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <functional>
namespace part_fixture {
using namespace cad;
using namespace modeling_fixture;
using support_fixture::ref;
inline void mark(QTemporaryDir &root) {
    CHECK(root.isValid());
    QFile f(root.filePath(".cad-test-root"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("disposable\n");
}
inline QString manifest(const QString &path) {
    storage::Database db(path);
    return db.scalar("SELECT manifest FROM project_meta").toString();
}
// A Part document record as the UI sees it.
inline QCborMap record(const model::SupportDefinition &support, const QCborArray &intents,
                       const QCborArray &provenance = {}) {
    return fields(
        {{"type", "Part"},
         {"sketches", support.sketches},
         {"features", support.features},
         {"model_supports", support.map()},
         {"modeling", fields({{"version", 1}, {"intents", intents}, {"provenance", provenance}})}});
}
inline QSet<QString> set(const QStringList &ids) {
    return {ids.begin(), ids.end()};
}
// Ids of the intents with `flag` (suppressed or rolled_back) set.
inline QSet<QString> flagged(const QCborArray &intents, const char *flag = "suppressed") {
    QSet<QString> out;
    for (auto v : intents)
        if (v.toMap().value(QString::fromLatin1(flag)).toBool())
            out.insert(v.toMap().value("id").toString());
    return out;
}
// Ids of the FeatureManager rows matching `test`, nested rows included.
inline QSet<QString> rows(const QCborMap &d,
                          const std::function<bool(const model::HistoryItem &)> &test) {
    QSet<QString> out;
    std::function<void(const std::vector<model::HistoryItem> &)> scan =
        [&](const std::vector<model::HistoryItem> &items) {
            for (auto &item : items) {
                if (test(item))
                    out.insert(item.id);
                scan(item.children);
            }
        };
    scan(model::partHistory(d));
    return out;
}
// Top-level FeatureManager rows in order; rolled-back rows end with '*'.
inline QStringList topRows(const QCborMap &d) {
    QStringList out;
    for (auto &item : model::partHistory(d))
        out.append(item.id + (item.rolledBack ? "*" : ""));
    return out;
}
inline model::Datum principal(const QString &plane) {
    model::Datum d;
    d.kind = "DatumPlane";
    d.mode = "Principal";
    d.parameters = fields({{"plane", plane}});
    return d;
}
inline model::Datum offset(const QString &from, double distance) {
    model::Datum d;
    d.kind = "DatumPlane";
    d.mode = "Offset";
    d.parameters = fields({{"distance", distance}, {"count", 1}});
    d.references = {ref(from, "Plane")};
    return d;
}
inline model::Attachment attach(const QString &sketch, const QString &plane) {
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
    static constexpr double plateVolume = .04 * .03 * .01;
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
// A store with one Part document, created in a marked disposable root.
struct Store {
    QTemporaryDir root, files;
    storage::ProjectStore store;
    QString project = newId(), document = newId();
    explicit Store(const QString &name)
        : root(QDir::tempPath() + "/cad-module9-parity-" + name + "-XXXXXX"),
          files(QDir::tempPath() + "/cad-module9-parity-" + name + "-saved-XXXXXX"),
          store((mark(root), mark(files), root.path())) {
        store.create(project);
        store.execute(command("CreateDocument", fields({{"id", document},
                                                        {"properties_entity", newId()},
                                                        {"type", "Part"},
                                                        {"name", "Supports"},
                                                        {"units", "mm"}})));
    }
    wire::Envelope command(QString name, QCborMap payload = QCborMap{}) {
        wire::Envelope e;
        e.command = name;
        e.context.project = project;
        e.context.document = document;
        e.revision = store.revision();
        e.payload = payload;
        return e;
    }
    void commit(const model::SupportDefinition &supports, const QCborArray &intents) {
        store.execute(
            command("SetModelSupports", fields({{"model", supports.map()}, {"intents", intents}})));
    }
    double volume() {
        auto part = store.evaluatePart(document);
        return part.bodies.empty() ? 0. : part.measure(0).value("volume_m3").toDouble();
    }
    model::SupportDefinition stored() {
        return model::SupportDefinition::parse(
            store.featureState(document).value("supports").toMap());
    }
    // The accepted part as the UI sees it.
    QCborMap current() {
        auto state = store.featureState(document);
        auto modeling = state.value("modeling").toMap();
        return record(stored(), modeling.value("intents").toArray(),
                      modeling.value("provenance").toArray());
    }
};
} // namespace part_fixture
