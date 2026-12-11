// CM1 projected model-edge and external-vertex operands, natively. Nothing is seeded:
//  1. A 40 × 30 mm rectangle is drawn on the Front Plane, related and dimensioned, and
//     extruded 10 mm.
//  2. Reference Geometry > Edit supports converts the box's top front edge and its top
//     back-left vertex into a new sketch: each source is added, inspected and chosen
//     exactly.
//  3. Edit Sketch on that sketch. A line and two circles are drawn with pointer clicks and
//     related to the projections through the PropertyManager: a point on the edge, a
//     distance and an alignment to the vertex, a circle concentric with the vertex and a
//     circle tangent to the edge.
//  4. The converted members cannot be deleted.
//  5. Upstream, the base sketch's 30 mm dimension becomes 35 mm through Edit Sketch and
//     Modify. The conversion follows the edit and the drawn relations are solved again.
//     The result is saved and reopened.
#include "NativeCM5.hpp"

using namespace cad;
using namespace cm5_native;

namespace {
int rowOf(Drawing &d, const QString &id) {
    for (int i = 0; i < d.list->count(); ++i)
        if (d.id(i) == id)
            return i;
    return -1;
}
sketch::Sketch sketchOf(SessionCM5 &s, const QString &id) {
    for (auto &sk : sketch::parse(s.document().value("sketches").toArray()))
        if (sk.id == id)
            return sk;
    return {};
}
bool at(const sketch::Sketch &s, const QString &id, double xMm, double yMm) {
    auto p = s.entity(id).point;
    bool ok = std::abs(p.x * 1e3 - xMm) < 1e-6 && std::abs(p.y * 1e3 - yMm) < 1e-6;
    if (!ok)
        qWarning() << "Point" << id << "at" << p.x * 1e3 << p.y * 1e3 << "expected" << xMm << yMm;
    return ok;
}
// Chooses the exact candidate of the selected conversion source whose centre is `centre`
// (metres) after an inspection.
bool chooseExact(SessionCM5 &s, QDialog *d, int row, sketch::Vec3 centre) {
    auto *sources = d->findChild<QListWidget *>("supportSources");
    sources->setCurrentRow(row);
    auto *inspect = d->findChild<QPushButton *>("supportInspect0");
    wait([&] { return inspect->isEnabled(); });
    QSignalSpy spy(s.client, &Client::supportReferenceResolution);
    inspect->click();
    if (!wait([&] { return !spy.empty() && !s.client->outstanding(); }))
        return false;
    QCborMap chosen;
    for (auto value : spy[0][0].value<QCborMap>().value("descriptions").toArray()) {
        auto m = value.toMap();
        auto c = m.value("center_si").toArray();
        if (std::abs(c[0].toDouble() - centre[0]) < 1e-9 &&
            std::abs(c[1].toDouble() - centre[1]) < 1e-9 &&
            std::abs(c[2].toDouble() - centre[2]) < 1e-9)
            chosen = m.value("reference").toMap();
    }
    auto *choices = d->findChild<QComboBox *>("supportReplacements");
    int index = choices->findData(QVariant::fromValue(chosen));
    if (chosen.empty() || index < 0) {
        qWarning() << "No exact candidate at" << centre[0] << centre[1] << centre[2]
                   << d->findChild<QLabel *>("supportStatus")->text();
        return false;
    }
    choices->setCurrentIndex(index);
    return true;
}
} // namespace

class ModelEdgeNative : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }

    void relationsToProjectedEdgeAndVertex() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        // 1. The box.
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-10, -10}, {50, 40}));
        auto sides = d.lines({{2, 1}, {38, -1}, {41, 28}, {-1, 31}, {2, 1}});
        QCOMPARE(sides.size(), size_t(4));
        QVERIFY(d.relate("Horizontal", {sides[0]}));
        QVERIFY(d.relate("Horizontal", {sides[2]}));
        QVERIFY(d.relate("Vertical", {sides[1]}));
        QVERIFY(d.relate("Vertical", {sides[3]}));
        QVERIFY(d.relate("Coincident", {origin, sides[0]}));
        QVERIFY(d.relate("Coincident", {origin, sides[3]}));
        QVERIFY(d.relate("Length", {sides[0]}, "40 mm"));
        QVERIFY(d.relate("Length", {sides[1]}, "30 mm"));
        QVERIFY(d.solve());
        auto base = d.finish();
        QVERIFY(base);
        QVERIFY(hasPoints(*base, {{0, 0}, {40, 0}, {40, 30}, {0, 30}}, 1e-9));
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, base->id);
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
        QVERIFY(previewAndAccept(s));
        const double volume = 40 * 30 * 10 * 1e-9;
        checkNear(measuredVolume(s), volume, volume * 1e-9);
        auto box = intents(s)[0].toMap().value("id").toString();

        // 2. Convert the top front edge and the top back-left vertex into a new sketch.
        bool entered = false, applied = false;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *dialog) {
                entered = true;
                dialog->findChild<QComboBox *>("supportKind")->setCurrentText("Convert Entities");
                auto *target = dialog->findChild<QComboBox *>("supportTarget");
                target->setCurrentIndex(target->findData(QString()));
                auto *box0 = dialog->findChild<QComboBox *>("supportReference0");
                auto add = [&](const QString &role) {
                    int row = -1;
                    for (int i = 0; i < box0->count(); ++i) {
                        auto m = box0->itemData(i).value<QCborMap>();
                        if (m.value("object") == box && m.value("role") == role)
                            row = i;
                    }
                    if (row < 0)
                        return false;
                    box0->setCurrentIndex(row);
                    auto *addSource = dialog->findChild<QPushButton *>("supportAddSource");
                    if (!wait([&] { return addSource->isEnabled(); }))
                        return false;
                    int before = dialog->findChild<QListWidget *>("supportSources")->count();
                    addSource->click();
                    if (dialog->findChild<QListWidget *>("supportSources")->count() != before + 1)
                        return false;
                    return true;
                };
                auto *status = dialog->findChild<QLabel *>("supportStatus");
                if (!add("Edge") || !add("Vertex") || !chooseExact(s, dialog, 0, {.02, 0, .01}) ||
                    !chooseExact(s, dialog, 1, {0, .03, .01})) {
                    qWarning() << "Conversion sources not chosen:" << status->text();
                    dialog->reject();
                    return;
                }
                QTest::mouseClick(dialog->findChild<QPushButton *>("supportPreview"),
                                  Qt::LeftButton);
                auto *apply = dialog->findChild<QPushButton *>("supportApply");
                if (!wait([&] { return apply->isEnabled(); })) {
                    qWarning() << "Conversion preview refused:" << status->text();
                    dialog->reject();
                    return;
                }
                QTest::mouseClick(apply, Qt::LeftButton);
                applied = wait([&] { return !dialog->isVisible(); });
                if (!applied)
                    dialog->reject();
            },
            "supportEditor");
        s.window->command("supports.edit")->trigger();
        QVERIFY(entered && s.idle());
        QVERIFY2(applied, qPrintable(s.client->state().message));
        auto supports = model::editableSupports(s.document());
        QCOMPARE(supports.conversions.size(), size_t(1));
        QVERIFY(supports.conversions[0].slotIdentity);
        auto targetId = supports.conversions[0].sketch;
        sketch::Sketch converted;
        for (auto &sk : sketch::parse(s.document().value("sketches").toArray()))
            if (sk.id == targetId)
                converted = sk;
        QString edge, vertex;
        for (auto &e : converted.entities)
            if (e.kind == "Line")
                edge = e.id;
        for (auto &e : converted.entities)
            if (e.kind == "Point" && e.id != converted.entity(edge).a &&
                e.id != converted.entity(edge).b)
                vertex = e.id;
        QVERIFY(!edge.isEmpty() && !vertex.isEmpty());
        QVERIFY(at(converted, vertex, 0, 30));

        // 3. Draw in the converted sketch and relate the drawing to the projections.
        QVERIFY(d.edit(targetId));
        QVERIFY(d.show({-10, -10}, {50, 40}));
        int from = d.list->count();
        auto drawn = d.lines({{35, 4}, {34, 26}});
        QCOMPARE(drawn.size(), size_t(1));
        auto points = d.rows(from, "Point");
        QCOMPARE(points.size(), size_t(2));
        int p1 = points[0], p2 = points[1];
        int ring = d.circle({5, 25}, {11, 25});
        int touching = d.circle({30, 9}, {34.5, 9});
        QVERIFY(ring >= 0 && touching >= 0);
        auto centres = d.rows(points[1] + 1, "Point");
        QCOMPARE(centres.size(), size_t(2));
        int ringCentre = centres[0], q = centres[1];
        int r = d.guidePoint({3, 7});
        QVERIFY(r >= 0);
        int edgeRow = rowOf(d, edge), vertexRow = rowOf(d, vertex);
        QVERIFY(edgeRow >= 0 && vertexRow >= 0);
        QVERIFY(d.relate("Coincident", {p1, edgeRow}));
        QVERIFY(d.relate("Distance", {p1, vertexRow}, "50 mm"));
        QVERIFY(d.relate("Horizontal", {p2, vertexRow}));
        QVERIFY(d.relate("Vertical", {p1, p2}));
        QVERIFY(d.relate("Concentric", {ring, vertexRow}));
        QVERIFY(d.relate("Radius", {ring}, "5 mm"));
        QVERIFY(d.relate("Tangent", {edgeRow, touching}));
        QVERIFY(d.relate("Radius", {touching}, "4 mm"));
        QVERIFY(d.relate("Vertical", {q, p1}));
        QVERIFY(d.relate("Vertical", {r, vertexRow}));
        QVERIFY(d.relate("Horizontal", {r, q}));
        auto ids = std::vector<QString>{d.id(p1),   d.id(p2),       d.id(ringCentre), d.id(q),
                                        d.id(ring), d.id(touching), d.id(r)};
        QVERIFY(d.solve(false));
        QVERIFY(d.finish());
        sketch::Sketch solved;
        for (auto &sk : sketch::parse(s.document().value("sketches").toArray()))
            if (sk.id == targetId)
                solved = sk;
        QVERIFY(at(solved, ids[0], 40, 0));
        QVERIFY(at(solved, ids[1], 40, 30));
        QVERIFY(at(solved, ids[2], 0, 30));
        QVERIFY(at(solved, ids[3], 40, 4));
        QVERIFY(at(solved, ids[6], 0, 4));
        QVERIFY(std::abs(solved.entity(ids[4]).radius - .005) < 1e-12);
        QVERIFY(std::abs(solved.entity(ids[5]).radius - .004) < 1e-12);
        QVERIFY(fullyDefined(s, solved));
        supports = model::editableSupports(s.document());
        QVERIFY(supports.conversions[0].copies);

        // 4. The converted members are read-only; then save and reopen.
        QVERIFY(d.edit(targetId));
        d.pick("Select / drag");
        d.list->clearSelection();
        d.list->item(rowOf(d, vertex))->setSelected(true);
        auto *remove = widget<QPushButton>(s, "deleteSelectedEntity");
        QVERIFY(remove->isEnabled());
        remove->click();
        QCOMPARE(widget<QLabel>(s, "sketchContext")->text(),
                 QString(SketchPanel::convertedReadOnly));
        QVERIFY(s.idle());
        QVERIFY(rowOf(d, vertex) >= 0);
        s.window->command("sketch.cancel")->trigger();
        QVERIFY(wait([&] { return !d.panel->active() && !s.client->outstanding(); }));
        // 5. Upstream: the box becomes 35 mm deep. Edit Sketch on the base sketch, Modify on
        //    its 30 mm dimension, Finish. The converted members follow the edit (references
        //    follow upstream edits) and the drawn geometry is solved again against them.
        QString depth;
        for (auto &c : base->constraints)
            if (c.kind == "Length" && std::abs(c.value - .03) < 1e-12)
                depth = c.id;
        QVERIFY(!depth.isEmpty());
        QVERIFY(changeDimension(s, d, base->id, depth, "35 mm"));
        const double deeper = 40 * 35 * 10 * 1e-9;
        checkNear(measuredVolume(s), deeper, deeper * 1e-9);
        auto followed = sketchOf(s, targetId);
        QCOMPARE(followed.entities.size(), solved.entities.size());
        QVERIFY(at(followed, vertex, 0, 35));
        // The edge may run either way: its ends are (0, 0) and (40, 0) mm.
        auto ends = std::minmax(followed.entity(followed.entity(edge).a).point.x,
                                followed.entity(followed.entity(edge).b).point.x);
        QVERIFY(std::abs(ends.first) < 1e-9 && std::abs(ends.second - .04) < 1e-9);
        QVERIFY(std::abs(followed.entity(followed.entity(edge).a).point.y) < 1e-9 &&
                std::abs(followed.entity(followed.entity(edge).b).point.y) < 1e-9);
        // The point on the edge stays 50 mm from the vertex: x = sqrt(50^2 - 35^2) mm.
        const double reach = std::sqrt(50. * 50 - 35. * 35);
        QVERIFY(at(followed, ids[0], reach, 0));
        QVERIFY(at(followed, ids[1], reach, 35));
        QVERIFY(at(followed, ids[2], 0, 35));
        QVERIFY(at(followed, ids[3], reach, 4));
        QVERIFY(at(followed, ids[6], 0, 4));
        QVERIFY(std::abs(followed.entity(ids[4]).radius - .005) < 1e-12);
        QVERIFY(std::abs(followed.entity(ids[5]).radius - .004) < 1e-12);
        QVERIFY(fullyDefined(s, followed));
        auto sketches = s.document().value("sketches").toArray();
        saveReopen(s, "model-edge-operands", deeper, deeper * 1e-9);
        QCOMPARE(s.document().value("sketches").toArray(), sketches);
    }
};

int main(int argc, char **argv) {
    return cm5_native::run<ModelEdgeNative>(argc, argv);
}
#include "model_edge_native.moc"
