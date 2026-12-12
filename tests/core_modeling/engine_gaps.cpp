// CM2-B engine gaps: Instances to Skip, editable sketch patterns (stored definitions),
// fillet "Keep constrained corners", and the sketch-pattern-definitions store contract.
#include "persistence/ProjectStore.hpp"
#include "sketch/LineEditing.hpp"
#include "sketch/Solver.hpp"
#include "support/check.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
using namespace cad;
using sketch::fields;
namespace {
struct Preview {
    sketch::Sketch sketch;
    QCborArray affected;
};
Preview preview(const sketch::Sketch &s, QCborMap request) {
    auto result = sketch::previewLineEdit(s, request);
    auto out = sketch::Sketch::parse(result.value("candidate").toMap());
    auto solved = sketch::solve(out);
    if (!solved.valid)
        throw std::runtime_error(
            (request.value("mode").toString() + ": " + solved.status + " " + solved.message)
                .toStdString());
    return {out, result.value("affected_constraints").toArray()};
}
QCborMap lastRecord(const sketch::Sketch &s) {
    return s.edits.last().toMap();
}
QList<int> instanceIndices(const QCborMap &record) {
    QList<int> out;
    for (auto v : record.value("definition").toMap().value("instances").toArray())
        out.append(int(v.toMap().value("index").toInteger()));
    return out;
}
QStringList instanceMembers(const QCborMap &record, int index) {
    for (auto v : record.value("definition").toMap().value("instances").toArray())
        if (v.toMap().value("index").toInteger() == index) {
            QStringList ids;
            for (auto id : v.toMap().value("members").toArray())
                ids.append(id.toString());
            return ids;
        }
    return {};
}
sketch::Sketch withRecord(sketch::Sketch s, const QCborMap &record) {
    s.edits[s.edits.size() - 1] = record;
    return s;
}

void instancesToSkip() {
    // Linear 3 x 2: index = i * count2 + j. Skipping 1 and 4 keeps 2, 3 and 5.
    sketch::Sketch s;
    auto circle = s.circle(s.point({0, 0}), .002);
    auto out = preview(s, fields({{"mode", "Linear pattern"},
                                  {"source", circle},
                                  {"count1", 3},
                                  {"spacing1", .01},
                                  {"count2", 2},
                                  {"spacing2", .02},
                                  {"skip", QCborArray{4, 1}}}))
                   .sketch;
    auto record = lastRecord(out);
    CHECK(record.value("descendants").toArray().size() == 3);
    CHECK((instanceIndices(record) == QList<int>{2, 3, 5}));
    auto definition = record.value("definition").toMap();
    CHECK(definition.value("version").toInteger() == 1);
    CHECK((definition.value("skip").toArray() == QCborArray{1, 4}));
    CHECK(definition.value("parameters").toMap().value("count1").toInteger() == 3);
    auto &five = out.entity(instanceMembers(record, 5).front());
    near(out.entity(five.a).point.x, .02, 1e-12);
    near(out.entity(five.a).point.y, .02, 1e-12);
    // Skipped positions hold no copy.
    for (auto &e : out.entities)
        if (e.kind == "Circle")
            CHECK(sketch::length(out.entity(e.a).point, {0, .02}) > 1e-9);

    // Circular 6 with index 3 skipped keeps 1, 2, 4 and 5.
    sketch::Sketch c;
    auto seed = c.circle(c.point({.02, 0}), .002);
    auto circular = fields(
        {{"mode", "Circular pattern"}, {"source", seed}, {"count", 6}, {"skip", QCborArray{3}}});
    auto cOut = preview(c, circular).sketch;
    CHECK((instanceIndices(lastRecord(cOut)) == QList<int>{1, 2, 4, 5}));
    for (auto &e : cOut.entities)
        if (e.kind == "Circle")
            CHECK(sketch::length(cOut.entity(e.a).point, {-.02, 0}) > 1e-9);

    // Invalid skips: the seed, out of range, duplicates, non-integers, or skipping all.
    for (auto bad : {QCborArray{0}, QCborArray{6}, QCborArray{2, 2}, QCborArray{1.5},
                     QCborArray{1, 2, 3, 4, 5}}) {
        auto request = circular;
        request.insert(QStringLiteral("skip"), bad);
        rejects([&] { sketch::previewLineEdit(c, request); });
    }
    auto badType = circular;
    badType.insert(QStringLiteral("skip"), 3);
    rejects([&] { sketch::previewLineEdit(c, badType); });
}

void editPattern() {
    sketch::Sketch s;
    auto seed = s.line(s.point({0, 0}), s.point({0, .01}));
    auto applied = preview(s, fields({{"mode", "Linear pattern"},
                                      {"source", seed},
                                      {"count1", 3},
                                      {"spacing1", .01}}))
                       .sketch;
    auto record = lastRecord(applied);
    auto recordId = record.value("id").toString();
    auto second = instanceMembers(record, 2).front();
    // A relation and a dimension attached to instance 2.
    sketch::Constraint vertical;
    vertical.kind = "Vertical";
    vertical.a = second;
    applied.constraints.push_back(vertical);
    sketch::Constraint len;
    len.kind = "Length";
    len.a = second;
    len.value = .01;
    applied.constraints.push_back(len);
    CHECK(sketch::solve(applied).valid);

    // Reopen with the parameters changed: instance identities survive and move.
    auto grown = preview(
        applied,
        fields({{"mode", "Edit pattern"}, {"edit", recordId}, {"count1", 4}, {"spacing1", .015}}));
    CHECK(grown.affected.isEmpty());
    CHECK(grown.sketch.edits.size() == applied.edits.size());
    auto grownRecord = lastRecord(grown.sketch);
    CHECK(grownRecord.value("id").toString() == recordId);
    CHECK((instanceIndices(grownRecord) == QList<int>{1, 2, 3}));
    CHECK(instanceMembers(grownRecord, 2).front() == second);
    near(grown.sketch.entity(grown.sketch.entity(second).a).point.x, .03, 1e-12);
    CHECK(grown.sketch.constraints.size() == applied.constraints.size());
    auto params = grownRecord.value("definition").toMap().value("parameters").toMap();
    CHECK(params.value("count1").toInteger() == 4);
    near(params.value("spacing1").toDouble(), .015, 1e-15);
    near(params.value("angle1").toDouble(), 0, 1e-15);

    // Skipping instance 2 removes it and discloses the relations attached to it.
    auto skipped =
        preview(grown.sketch,
                fields({{"mode", "Edit pattern"}, {"edit", recordId}, {"skip", QCborArray{2}}}));
    CHECK(skipped.affected.size() == 2);
    rejects([&] { skipped.sketch.entity(second); });
    auto skippedRecord = lastRecord(skipped.sketch);
    CHECK((instanceIndices(skippedRecord) == QList<int>{1, 3}));
    CHECK(skippedRecord.value("removed_constraints").toArray().size() == 2);
    // Orphan instance points are removed with the instance.
    int points = 0;
    for (auto &e : skipped.sketch.entities)
        points += e.kind == "Point";
    CHECK(points == 6);
    // Restoring the skipped instance regenerates it (a new identity).
    auto restored =
        preview(skipped.sketch,
                fields({{"mode", "Edit pattern"}, {"edit", recordId}, {"skip", QCborArray{}}}));
    CHECK((instanceIndices(lastRecord(restored.sketch)) == QList<int>{1, 2, 3}));
    CHECK(instanceMembers(lastRecord(restored.sketch), 2).front() != second);
    // The pattern follows its seed when the seed has moved.
    auto moved = restored.sketch;
    moved.entity(moved.entity(seed).b).point = {0, .02};
    auto followed = preview(moved, fields({{"mode", "Edit pattern"}, {"edit", recordId}}));
    auto third = instanceMembers(lastRecord(followed.sketch), 3).front();
    near(followed.sketch.entity(followed.sketch.entity(third).b).point.y, .02, 1e-12);

    // Circular edits keep the definition's center and change the count.
    sketch::Sketch c;
    auto cs = c.arc(c.point({.02, 0}), .003, 0, 1);
    auto cOut = preview(c, fields({{"mode", "Circular pattern"},
                                   {"source", cs},
                                   {"count", 4},
                                   {"center_x", .01},
                                   {"center_y", 0.}}))
                    .sketch;
    auto cId = lastRecord(cOut).value("id").toString();
    auto cEdit = preview(cOut, fields({{"mode", "Edit pattern"}, {"edit", cId}, {"count", 2}}));
    auto cRecord = lastRecord(cEdit.sketch);
    CHECK((instanceIndices(cRecord) == QList<int>{1}));
    auto &half = cEdit.sketch.entity(instanceMembers(cRecord, 1).front());
    near(cEdit.sketch.entity(half.a).point.x, 0, 1e-12);
    near(std::abs(half.start), 3.141592653589793, 1e-12);

    // Refusals: unknown record, a record without a definition, an unknown key, a
    // later edit that consumed an instance, and a deleted seed.
    rejects([&] {
        sketch::previewLineEdit(applied, fields({{"mode", "Edit pattern"}, {"edit", newId()}}));
    });
    auto legacy = record;
    legacy.remove(QStringLiteral("definition"));
    rejects([&] {
        sketch::previewLineEdit(withRecord(applied, legacy),
                                fields({{"mode", "Edit pattern"}, {"edit", recordId}}));
    });
    rejects([&] {
        sketch::previewLineEdit(
            applied, fields({{"mode", "Edit pattern"}, {"edit", recordId}, {"count", 3}}));
    });
    auto consumed = preview(applied, fields({{"mode", "Offset entities"},
                                             {"source", instanceMembers(record, 1).front()},
                                             {"distance", .002}}))
                        .sketch;
    rejects([&] {
        sketch::previewLineEdit(consumed, fields({{"mode", "Edit pattern"}, {"edit", recordId}}));
    });
    auto noSeed = applied;
    std::erase_if(noSeed.entities, [&](auto &e) { return e.id == seed; });
    rejects([&] {
        sketch::previewLineEdit(noSeed, fields({{"mode", "Edit pattern"}, {"edit", recordId}}));
    });
}

void definitionValidation() {
    sketch::Sketch s;
    auto seed = s.circle(s.point({0, 0}), .002);
    auto out =
        preview(s, fields({{"mode", "Linear pattern"}, {"source", seed}, {"count1", 3}})).sketch;
    auto record = lastRecord(out);
    sketch::Sketch::parse(out.map());
    auto tamper = [&](auto change) {
        auto r = record;
        auto d = r.value("definition").toMap();
        change(r, d);
        r.insert(QStringLiteral("definition"), d);
        auto bad = withRecord(out, r);
        rejects([&] { sketch::Sketch::parse(bad.map()); });
    };
    tamper([](QCborMap &, QCborMap &d) { d.insert(QStringLiteral("version"), 2); });
    tamper([](QCborMap &, QCborMap &d) { d.insert(QStringLiteral("extra"), 1); });
    tamper([](QCborMap &, QCborMap &d) {
        auto p = d.value("parameters").toMap();
        p.insert(QStringLiteral("count"), 3);
        d.insert(QStringLiteral("parameters"), p);
    });
    tamper([](QCborMap &, QCborMap &d) {
        auto p = d.value("parameters").toMap();
        p.remove(QStringLiteral("spacing1"));
        d.insert(QStringLiteral("parameters"), p);
    });
    tamper([](QCborMap &, QCborMap &d) { d.insert(QStringLiteral("skip"), QCborArray{1}); });
    tamper([](QCborMap &, QCborMap &d) { d.insert(QStringLiteral("skip"), QCborArray{3}); });
    tamper([](QCborMap &, QCborMap &d) {
        auto i = d.value("instances").toArray();
        auto first = i[0].toMap();
        first.insert(QStringLiteral("members"), QCborArray{newId()});
        i[0] = first;
        d.insert(QStringLiteral("instances"), i);
    });
    tamper([](QCborMap &, QCborMap &d) {
        auto i = d.value("instances").toArray();
        i.removeLast();
        d.insert(QStringLiteral("instances"), i);
    });
    tamper([](QCborMap &r, QCborMap &) { r.insert(QStringLiteral("mode"), "Mirror"); });
    auto notMap = record;
    notMap.insert(QStringLiteral("definition"), 1);
    rejects([&] { sketch::Sketch::parse(withRecord(out, notMap).map()); });
}

void keepConstrainedCorners() {
    // Two lines sharing a dimensioned corner point.
    auto fixture = [](sketch::Sketch &s, QString &corner, QString &h, QString &v,
                      QString &dimension) {
        auto origin = s.point({0, 0});
        corner = s.point({.03, 0});
        auto top = s.point({.03, .02});
        h = s.line(origin, corner);
        v = s.line(corner, top);
        sketch::Constraint fixed;
        fixed.kind = "Fixed";
        fixed.a = origin;
        s.constraints.push_back(fixed);
        sketch::Constraint d;
        d.kind = "Distance";
        d.a = origin;
        d.b = corner;
        d.value = .03;
        s.constraints.push_back(d);
        dimension = d.id;
    };
    sketch::Sketch s;
    QString corner, h, v, dimension;
    fixture(s, corner, h, v, dimension);
    auto plain = preview(s, fields({{"mode", "Fillet"}, {"source", corner}, {"radius", .005}}));
    CHECK(plain.affected.size() == 1); // the dimension to the corner is lost
    auto kept = preview(
        s,
        fields({{"mode", "Fillet"}, {"source", corner}, {"radius", .005}, {"keep_corner", true}}));
    CHECK(kept.affected.isEmpty());
    auto &sharp = kept.sketch.entity(corner);
    CHECK(sharp.construction);
    near(sharp.point.x, .03, 1e-12);
    bool dimensionKept = false, intersection = false;
    for (auto &c : kept.sketch.constraints) {
        dimensionKept = dimensionKept || c.id == dimension;
        intersection = intersection || (c.kind == "Intersection" && c.a == corner &&
                                        ((c.b == h && c.third == v) || (c.b == v && c.third == h)));
    }
    CHECK(dimensionKept && intersection);
    auto record = lastRecord(kept.sketch);
    CHECK(record.value("descendants").toArray().contains(QCborValue(corner)));
    // The dimension still drives the virtual sharp: change it and the trimmed lines follow.
    auto driven = kept.sketch;
    for (auto &c : driven.constraints)
        if (c.id == dimension)
            c.value = .04;
    auto solved = sketch::solve(driven);
    CHECK(solved.valid);
    near(sketch::length(solved.sketch.entity(corner).point, {0, 0}), .04, 1e-7);

    // Two separate lines whose ends cross: the trimmed ends are not at the corner, so a
    // new construction sharp is created at the virtual intersection.
    sketch::Sketch crossing;
    auto x1 = crossing.line(crossing.point({-.02, 0}), crossing.point({.005, 0}));
    auto x2 = crossing.line(crossing.point({0, -.005}), crossing.point({0, .02}));
    auto crossed = preview(crossing, fields({{"mode", "Fillet"},
                                             {"source", x1},
                                             {"boundaries", QCborArray{x2}},
                                             {"radius", .003},
                                             {"keep_corner", true}}))
                       .sketch;
    auto crossedRecord = lastRecord(crossed).value("descendants").toArray();
    CHECK(crossedRecord.size() == 4);
    auto &created = crossed.entity(crossedRecord[3].toString());
    CHECK(created.kind == "Point" && created.construction);
    near(sketch::length(created.point, {0, 0}), 0, 1e-12);
    // A line/arc corner has no Intersection support: Keep constrained corners is refused.
    sketch::Sketch la;
    auto l = la.line(la.point({-.02, 0}), la.point({0, 0}));
    auto arc = la.arc(la.point({.02, 0}), .02, 3.141592653589793 / 2, 3.141592653589793 / 2);
    auto lineArc = fields(
        {{"mode", "Fillet"}, {"source", l}, {"boundaries", QCborArray{arc}}, {"radius", .003}});
    preview(la, lineArc);
    lineArc.insert(QStringLiteral("keep_corner"), true);
    rejects([&] { sketch::previewLineEdit(la, lineArc); });
    rejects([&] {
        sketch::previewLineEdit(
            s,
            fields({{"mode", "Fillet"}, {"source", corner}, {"radius", .005}, {"keep_corner", 1}}));
    });
}

void sharedRadiusCorners() {
    sketch::Sketch s;
    auto ids = s.polyline({{0, 0}, {.04, 0}, {.04, .03}, {0, .03}}, true);
    QStringList corners;
    for (auto &e : s.entities)
        if (e.kind == "Point")
            corners.append(e.id);
    CHECK(corners.size() == 4);
    auto out = preview(s, fields({{"mode", "Fillet"},
                                  {"source", corners[1]},
                                  {"boundaries", QCborArray{corners[2], corners[3]}},
                                  {"radius", .004}}));
    int arcs = 0;
    QStringList arcIds;
    for (auto &e : out.sketch.entities)
        if (e.kind == "Arc") {
            ++arcs;
            arcIds.append(e.id);
            near(e.radius, .004, 1e-12);
        }
    CHECK(arcs == 3);
    CHECK(out.sketch.edits.size() == 3);
    int equal = 0;
    for (auto &c : out.sketch.constraints)
        equal += c.kind == "Equal" && arcIds.contains(c.a) && arcIds.contains(c.b);
    CHECK(equal == 2);
    // One radius drives them all: a Radius on the first arc moves every fillet.
    auto driven = out.sketch;
    sketch::Constraint radius;
    radius.kind = "Radius";
    radius.a = driven.edits.at(0).toMap().value("descendants").toArray()[2].toString();
    radius.value = .005;
    driven.constraints.push_back(radius);
    auto solved = sketch::solve(driven);
    CHECK(solved.valid);
    for (auto id : arcIds)
        near(solved.sketch.entity(id).radius, .005, 1e-7);
    rejects([&] {
        sketch::previewLineEdit(s, fields({{"mode", "Fillet"},
                                           {"source", corners[1]},
                                           {"boundaries", QCborArray{corners[1]}},
                                           {"radius", .004}}));
    });
    CHECK(ids.size() == 4);
}

// An offset chain picked out of order (as the PropertyManager lists picks in sketch order) is
// walked into its connected order from the first pick.
void offsetChainOrder() {
    sketch::Sketch s;
    auto loop = s.rectangle({0, 0}, {.04, .03});
    QStringList lines;
    for (auto id : loop)
        if (s.entity(id).kind == "Line")
            lines.append(id);
    CHECK(lines.size() == 4);
    auto run = [&](QCborArray chain) {
        return preview(s, fields({{"mode", "Offset entities"},
                                  {"source", chain[0]},
                                  {"chain", chain},
                                  {"distance", .005}}))
            .sketch;
    };
    auto ordered = run({lines[0], lines[1], lines[2], lines[3]});
    auto shuffled = run({lines[0], lines[2], lines[3], lines[1]});
    CHECK(lastRecord(ordered).value("descendants").toArray().size() == 4);
    CHECK(lastRecord(shuffled).value("descendants").toArray().size() == 4);
    auto extent = [](const sketch::Sketch &out) {
        double low = 1, high = -1;
        for (auto id : lastRecord(out).value("descendants").toArray())
            for (auto p : {out.entity(out.entity(id.toString()).a).point,
                           out.entity(out.entity(id.toString()).b).point}) {
                low = std::min(low, p.x);
                high = std::max(high, p.x);
            }
        return high - low;
    };
    near(extent(shuffled), extent(ordered), 1e-12);
    // A chain with a gap is still refused.
    sketch::Sketch gap;
    auto g1 = gap.line(gap.point({0, 0}), gap.point({.01, 0}));
    auto g2 = gap.line(gap.point({.02, 0}), gap.point({.03, 0}));
    auto g3 = gap.line(gap.point({.03, 0}), gap.point({.03, .01}));
    rejects([&] {
        sketch::previewLineEdit(gap, fields({{"mode", "Offset entities"},
                                             {"source", g1},
                                             {"chain", QCborArray{g1, g2, g3}},
                                             {"distance", .002}}));
    });
}

void mark(QString path) {
    QFile f(path + "/.cad-test-root");
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("disposable\n");
}
void storeContract() {
    QTemporaryDir root(QDir::tempPath() + "/cad-module3-cm2b-patterns-XXXXXX"),
        files(QDir::tempPath() + "/cad-module3-cm2b-pattern-files-XXXXXX");
    CHECK(root.isValid() && files.isValid());
    mark(root.path());
    mark(files.path());
    storage::ProjectStore store(root.path());
    auto project = newId(), doc = newId();
    store.create(project);
    auto command = [&](QString name, QCborMap p = QCborMap{}) {
        wire::Envelope e;
        e.context.project = project;
        e.context.document = doc;
        e.command = name;
        e.payload = p;
        e.revision = store.revision();
        return e;
    };
    store.execute(command("CreateDocument", fields({{"id", doc},
                                                    {"type", "Part"},
                                                    {"name", "Patterns"},
                                                    {"units", "mm"},
                                                    {"properties_entity", newId()}})));
    sketch::Sketch s;
    auto seed = s.circle(s.point({0, 0}), .002);
    store.execute(command("SetSketches", fields({{"sketches", sketch::encode({s})}})));
    auto legacy = files.filePath("legacy.cadproj");
    store.save(command("SaveProject"), legacy);
    {
        storage::Database db(store.workingPath(), true);
        CHECK(!db.scalar("SELECT manifest FROM project_meta")
                   .toString()
                   .contains(";sketch-pattern-definitions=1"));
    }
    auto out = preview(s, fields({{"mode", "Linear pattern"},
                                  {"source", seed},
                                  {"count1", 4},
                                  {"skip", QCborArray{2}}}))
                   .sketch;
    store.execute(command("SetSketches", fields({{"sketches", sketch::encode({out})}})));
    auto accepted = store.sketches(doc);
    {
        storage::Database db(store.workingPath(), true);
        CHECK(db.scalar("SELECT manifest FROM project_meta")
                  .toString()
                  .endsWith(";conversion-v5=1;sketch-pattern-definitions=1"));
    }
    auto saved = files.filePath("patterns.cadproj");
    store.save(command("SaveProject"), saved);
    store.close();
    store.open(saved, "Saved");
    CHECK(store.sketches(doc) == accepted);
    auto reopened = sketch::parse(store.sketches(doc));
    auto record = reopened.front().edits.last().toMap();
    CHECK((instanceIndices(record) == QList<int>{1, 3}));
    // Edit after reopening: the stored definition is enough.
    auto edited =
        preview(reopened.front(),
                fields({{"mode", "Edit pattern"}, {"edit", record.value("id")}, {"count1", 5}}))
            .sketch;
    store.execute(command("SetSketches", fields({{"sketches", sketch::encode({edited})}})));
    CHECK((instanceIndices(lastRecord(sketch::parse(store.sketches(doc)).front())) ==
           QList<int>{1, 3, 4}));
    // Undo keeps the newer manifest: the history still holds definitions.
    store.execute(command("Undo"));
    store.execute(command("Undo"));
    {
        storage::Database db(store.workingPath(), true);
        CHECK(db.scalar("SELECT manifest FROM project_meta")
                  .toString()
                  .endsWith(";sketch-pattern-definitions=1"));
    }
    store.close();
    // An older reader (rank 23 manifest) is refused instead of dropping definitions.
    auto forged = files.filePath("forged.cadproj");
    CHECK(QFile::copy(saved, forged));
    {
        storage::Database db(forged);
        auto m = db.scalar("SELECT manifest FROM project_meta").toString();
        db.run("UPDATE project_meta SET manifest=?",
               {m.section(";sketch-pattern-definitions=1", 0, 0)});
    }
    rejects([&] { store.open(forged, "Saved"); });
    // A project without definitions still opens with the older manifest.
    store.open(legacy, "Saved");
    store.close();
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        instancesToSkip();
        editPattern();
        definitionValidation();
        keepConstrainedCorners();
        sharedRadiusCorners();
        offsetChainOrder();
        storeContract();
    });
}
