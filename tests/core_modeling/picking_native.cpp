// CM1 picking, natively: relation members picked on the sketch canvas, and Convert Entities
// sources picked in the 3D viewport. Nothing is seeded, and nothing is chosen from the
// PropertyManager entity list or the Support editor's reference boxes.
//
// canvasRelations (every session, also offscreen): a plate bounded by a cubic spline and a
// straight edge is drawn and extruded; its top spline and straight edges are converted into a
// new sketch. There, every relation member is picked with Ctrl/Cmd-click on the canvas at the
// entity's screen position:
//  - a drawn circle Tangent to the projected straight edge;
//  - a point Coincident with the projected straight edge;
//  - a drawn line Curve tangent to the projected spline (pick order sets the operands);
//  - points Horizontal and Vertical with two control points of the projected spline.
// A second Ctrl-click on a picked entity removes it, and a plain click on empty space clears
// the selection.
//
// selectionLogic (every session, no worker): the canvas's modifier-click signal and the
// viewport's edge and vertex pick ids, on their own.
//
// canvasConicRelations (every session): a plate with a circular and an elliptical hole; their
// top edges are converted. A drawn circle Concentric and a drawn arc Coradial with the converted
// circle, and a drawn line Tangent to the converted ellipse, every member picked on the canvas.
//
// viewportConversion (native sessions only; offscreen the 3D view has no graphics): the same
// plate; the top spline edge and top straight edge (Edge filter) and one top vertex (Vertex
// filter) are Ctrl-clicked in the 3D viewport. Reference Geometry > Edit supports then opens
// in Convert Entities with those three exact sources; preview and apply convert them. Then the
// top face is Ctrl-clicked (Face filter) and converted on its own: its outer edges, the spline
// and the straight edge, as SOLIDWORKS converts a selected face.
#include "NativeCM5.hpp"
#include "render/SketchView.hpp"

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
QStringList selectedIds(Drawing &d) {
    QStringList ids;
    for (auto *item : d.list->selectedItems())
        ids.append(item->data(Qt::UserRole).toString());
    return ids;
}
// A click on the canvas at a sketch position (millimetres), with modifiers.
void canvasClick(Drawing &d, sketch::Vec2 mm, Qt::KeyboardModifiers modifiers) {
    auto at = d.canvas->screen({mm.x * 1e-3, mm.y * 1e-3}).toPoint();
    QTest::mouseClick(d.canvas, Qt::LeftButton, modifiers, at);
}
// Clears the selection with a plain click on empty space, Ctrl/Cmd-clicks each position, and
// adds the relation. Returns false if the picks did not select `expected`, in that order of
// selection, or the relation was refused.
bool relatePicked(Drawing &d, const QString &kind, const std::vector<sketch::Vec2> &at,
                  const QStringList &expected, sketch::Vec2 empty) {
    d.pick("Select / drag");
    canvasClick(d, empty, Qt::NoModifier);
    if (!d.list->selectedItems().empty()) {
        qWarning() << "Plain click on empty space kept" << selectedIds(d);
        return false;
    }
    for (auto p : at)
        canvasClick(d, p, Qt::ControlModifier);
    auto chosen = selectedIds(d);
    if (chosen.size() != expected.size() ||
        !std::all_of(expected.begin(), expected.end(),
                     [&](auto &id) { return chosen.contains(id); })) {
        qWarning() << "Canvas picks selected" << chosen << "expected" << expected;
        return false;
    }
    auto *relation = widget<QComboBox>(d.s, "sketchRelation");
    relation->setCurrentText(kind);
    auto *add = widget<QPushButton>(d.s, "addSketchConstraint");
    if (relation->currentText() != kind || !add->isEnabled()) {
        qWarning() << "Relation refused:" << kind
                   << relation->itemData(relation->currentIndex(), Qt::ToolTipRole).toString();
        return false;
    }
    int before = widget<QListWidget>(d.s, "sketchConstraints")->count();
    add->click();
    return widget<QListWidget>(d.s, "sketchConstraints")->count() > before;
}
const sketch::Constraint *constraint(const sketch::Sketch &s, const QString &kind, const QString &a,
                                     const QString &b) {
    for (auto &c : s.constraints)
        if (c.kind == kind && c.a == a && c.b == b)
            return &c;
    return nullptr;
}
struct Plate {
    sketch::Sketch base;
    QString hump, plate;
    double volume = 0;
};
// The plate of cm1.spline_native: four Spline clicks, Complete spline, a straight edge clicked
// onto the spline's ends, extruded 10 mm.
std::optional<Plate> drawPlate(SessionCM5 &s, Drawing &d) {
    if (!d.begin("XY") || !d.show({50, -10}, {110, 40}))
        return {};
    int from = d.list->count();
    d.pick("Spline");
    for (sketch::Vec2 p : {sketch::Vec2{60, 0}, {70, 30}, {90, 30}, {100, 0}})
        if (!d.click(p))
            return {};
    widget<QPushButton>(s, "completeSketchSpline")->click();
    if (!s.idle())
        return {};
    auto curves = d.rows(from, "Spline");
    if (curves.size() != 1)
        return {};
    Plate plate;
    plate.hump = d.id(curves[0]);
    if (d.lines({{100, 0}, {60, 0}}).size() != 1 || !d.solve(false))
        return {};
    auto base = d.finish();
    if (!base)
        return {};
    plate.base = *base;
    auto *panel = s.window->findChild<FeaturePanel *>();
    panel->begin("Extrude");
    if (!s.idle())
        return {};
    chooseProfile(s, base->id);
    widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
    if (!previewAndAccept(s))
        return {};
    plate.plate = intents(s)[0].toMap().value("id").toString();
    plate.volume = measuredVolume(s);
    return plate;
}
// The one candidate of the selected source of `type` whose centre is at height `z` (metres).
bool chooseAtTop(SessionCM5 &s, QDialog *d, int row, const QString &type, double z) {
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
        if (m.value("geometry_type") != type ||
            std::abs(m.value("center_si").toArray()[2].toDouble() - z) > 1e-9)
            continue;
        if (!chosen.empty())
            return false;
        chosen = m.value("reference").toMap();
    }
    auto *choices = d->findChild<QComboBox *>("supportReplacements");
    int index = choices->findData(QVariant::fromValue(chosen));
    if (chosen.empty() || index < 0)
        return false;
    choices->setCurrentIndex(index);
    return true;
}
bool previewApply(QDialog *dialog) {
    QTest::mouseClick(dialog->findChild<QPushButton *>("supportPreview"), Qt::LeftButton);
    auto *apply = dialog->findChild<QPushButton *>("supportApply");
    if (!wait([&] { return apply->isEnabled(); })) {
        qWarning() << "Conversion preview refused:"
                   << dialog->findChild<QLabel *>("supportStatus")->text();
        return false;
    }
    QTest::mouseClick(apply, Qt::LeftButton);
    return wait([&] { return !dialog->isVisible(); });
}
// Converts the plate's top spline edge and top straight edge through the Support editor's
// reference boxes (the path that canvasRelations does not test).
QString convertTop(SessionCM5 &s, const QString &plate) {
    bool applied = false;
    auto modal = test::whenModal(
        s.window.get(),
        [&](QDialog *dialog) {
            dialog->findChild<QComboBox *>("supportKind")->setCurrentText("Convert Entities");
            auto *target = dialog->findChild<QComboBox *>("supportTarget");
            target->setCurrentIndex(target->findData(QString()));
            auto *box0 = dialog->findChild<QComboBox *>("supportReference0");
            auto add = [&] {
                int row = -1;
                for (int i = 0; i < box0->count(); ++i) {
                    auto m = box0->itemData(i).value<QCborMap>();
                    if (m.value("object") == plate && m.value("role") == "Edge")
                        row = i;
                }
                if (row < 0)
                    return false;
                box0->setCurrentIndex(row);
                auto *addSource = dialog->findChild<QPushButton *>("supportAddSource");
                if (!wait([&] { return addSource->isEnabled(); }))
                    return false;
                addSource->click();
                return true;
            };
            if (!add() || !add() || !chooseAtTop(s, dialog, 0, "Curve", .01) ||
                !chooseAtTop(s, dialog, 1, "Line", .01)) {
                dialog->reject();
                return;
            }
            applied = previewApply(dialog);
            if (!applied)
                dialog->reject();
        },
        "supportEditor");
    s.window->command("supports.edit")->trigger();
    if (!s.idle() || !applied)
        return {};
    auto supports = model::editableSupports(s.document());
    return supports.conversions.size() == 1 ? supports.conversions[0].sketch : QString();
}
// The candidate of the selected source of `type` whose centre is nearest `centre` (metres),
// within 1 mm: an ellipse's centre of mass is integrated only roughly.
bool chooseNear(SessionCM5 &s, QDialog *d, int row, const QString &type, sketch::Vec3 centre) {
    auto *sources = d->findChild<QListWidget *>("supportSources");
    sources->setCurrentRow(row);
    auto *inspect = d->findChild<QPushButton *>("supportInspect0");
    wait([&] { return inspect->isEnabled(); });
    QSignalSpy spy(s.client, &Client::supportReferenceResolution);
    inspect->click();
    if (!wait([&] { return !spy.empty() && !s.client->outstanding(); }))
        return false;
    QCborMap chosen;
    double nearest = 1e-3;
    for (auto value : spy[0][0].value<QCborMap>().value("descriptions").toArray()) {
        auto m = value.toMap();
        auto c = m.value("center_si").toArray();
        double off = std::hypot(c[0].toDouble() - centre[0], c[1].toDouble() - centre[1],
                                c[2].toDouble() - centre[2]);
        if (m.value("geometry_type") != type || off >= nearest)
            continue;
        nearest = off;
        chosen = m.value("reference").toMap();
    }
    auto *choices = d->findChild<QComboBox *>("supportReplacements");
    int index = choices->findData(QVariant::fromValue(chosen));
    if (chosen.empty() || index < 0) {
        qWarning() << "No" << type << "candidate near" << centre[0] << centre[1] << centre[2];
        return false;
    }
    choices->setCurrentIndex(index);
    return true;
}
// Converts the top edges of the two holes of the conic plate: the circle, then the ellipse.
QString convertHoles(SessionCM5 &s, const QString &plate) {
    bool applied = false;
    auto modal = test::whenModal(
        s.window.get(),
        [&](QDialog *dialog) {
            dialog->findChild<QComboBox *>("supportKind")->setCurrentText("Convert Entities");
            auto *target = dialog->findChild<QComboBox *>("supportTarget");
            target->setCurrentIndex(target->findData(QString()));
            auto *box0 = dialog->findChild<QComboBox *>("supportReference0");
            auto add = [&] {
                int row = -1;
                for (int i = 0; i < box0->count(); ++i) {
                    auto m = box0->itemData(i).value<QCborMap>();
                    if (m.value("object") == plate && m.value("role") == "Edge")
                        row = i;
                }
                if (row < 0)
                    return false;
                box0->setCurrentIndex(row);
                auto *addSource = dialog->findChild<QPushButton *>("supportAddSource");
                if (!wait([&] { return addSource->isEnabled(); }))
                    return false;
                addSource->click();
                return true;
            };
            if (!add() || !add() || !chooseNear(s, dialog, 0, "Curve", {.015, .015, .01}) ||
                !chooseNear(s, dialog, 1, "Curve", {.042, .015, .01})) {
                dialog->reject();
                return;
            }
            applied = previewApply(dialog);
            if (!applied)
                dialog->reject();
        },
        "supportEditor");
    s.window->command("supports.edit")->trigger();
    if (!s.idle() || !applied)
        return {};
    auto supports = model::editableSupports(s.document());
    return supports.conversions.size() == 1 ? supports.conversions[0].sketch : QString();
}
// The solved CurveTangent: the same point on both curves and parallel derivatives.
bool touching(const sketch::Sketch &s, const sketch::Constraint &c) {
    auto &a = s.entity(c.a), &b = s.entity(c.b);
    auto p = sketch::curveValue(s, a, c.value), q = sketch::curveValue(s, b, c.second);
    auto u = sketch::curveDerivative(s, a, c.value), v = sketch::curveDerivative(s, b, c.second);
    double gap = sketch::length(p, q),
           sine = (u.x * v.y - u.y * v.x) / (std::hypot(u.x, u.y) * std::hypot(v.x, v.y));
    if (gap > 1e-9 || std::abs(sine) > 1e-8) {
        qWarning() << "CurveTangent gap" << gap << "sine" << sine;
        return false;
    }
    return true;
}
// Distance from p to the infinite line through a and b.
double offLine(sketch::Vec2 p, sketch::Vec2 a, sketch::Vec2 b) {
    return std::abs((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)) / sketch::length(a, b);
}
sketch::Vec2 mm(sketch::Vec2 m) {
    return {m.x * 1e3, m.y * 1e3};
}
} // namespace

class PickingNative : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }

    void selectionLogic() {
        // Viewport pick ids: whole edges by their segment-free key, vertices by position.
        QCOMPARE(Viewport::edgeKey("body/edge/abc/segment/7"), QString("body/edge/abc"));
        QCOMPARE(Viewport::edgeKey("body/edge/abc"), QString("body/edge/abc"));
        auto vertex = Viewport::vertexId("body", {60.f, -0.5f, 10.f});
        QCOMPARE(vertex, QString("body/vertex/60.0000,-0.5000,10.0000"));
        QCOMPARE(Viewport::vertexOf(vertex), std::optional(QVector3D(60.f, -0.5f, 10.f)));
        QVERIFY(!Viewport::vertexOf("body/edge/abc/segment/0"));
        QVERIFY(!Viewport::vertexOf("body/vertex/1,2"));

        // The canvas: Ctrl/Cmd- or Shift-click on an entity asks to toggle it; a plain click
        // selects it (or nothing, on empty space); a modifier click on empty space does
        // nothing.
        sketch::Sketch sk;
        sketch::Entity a{.kind = "Point", .point = {0, 0}}, b{.kind = "Point", .point = {.02, 0}},
            line{.kind = "Line"}, far{.kind = "Point", .point = {0, .02}};
        line.a = a.id;
        line.b = b.id;
        sk.entities = {a, b, line, far};
        SketchView view;
        view.resize(400, 300);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.showSketch(sk, {}, true);
        QSignalSpy toggled(&view, &SketchView::selectionToggled),
            selected(&view, &SketchView::selected);
        auto at = [&](sketch::Vec2 m) { return view.screen(m).toPoint(); };
        QTest::mouseClick(&view, Qt::LeftButton, Qt::ControlModifier, at({.01, 0}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::MetaModifier, at({0, .02}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::ShiftModifier, at({.02, 0}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::ControlModifier, at({.015, .015}));
        QCOMPARE(toggled.size(), qsizetype(3));
        QCOMPARE(toggled[0][0].toString(), line.id);
        QCOMPARE(toggled[1][0].toString(), far.id);
        QCOMPARE(toggled[2][0].toString(), b.id);
        QVERIFY(selected.empty());
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({.01, 0}));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at({.015, .015}));
        QCOMPARE(selected.size(), qsizetype(2));
        QCOMPARE(selected[0][0].toString(), line.id);
        QCOMPARE(selected[1][0].toString(), QString());
        QCOMPARE(toggled.size(), qsizetype(3));
        // The highlight follows the whole selection, in pick order.
        view.setSelectedIds({far.id, line.id});
        QCOMPARE(view.selection(), (QStringList{far.id, line.id}));
    }

    void canvasRelations() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        auto plate = drawPlate(s, d);
        QVERIFY(plate);
        auto targetId = convertTop(s, plate->plate);
        QVERIFY(!targetId.isEmpty());
        auto converted = sketchOf(s, targetId);
        QString spline, edge;
        for (auto &e : converted.entities) {
            if (e.kind == "Spline")
                spline = e.id;
            if (e.kind == "Line")
                edge = e.id;
        }
        QVERIFY(!spline.isEmpty() && !edge.isEmpty());
        auto projected = converted.entity(spline);
        QCOMPARE(projected.poles.size(), size_t(4));
        QString left, right;
        for (auto &pole : projected.poles) {
            auto q = converted.entity(pole).point;
            if (sketch::length(
                    q, plate->base.entity(plate->base.entity(plate->hump).poles[1]).point) < 1e-12)
                left = pole;
            if (sketch::length(
                    q, plate->base.entity(plate->base.entity(plate->hump).poles[2]).point) < 1e-12)
                right = pole;
        }
        QVERIFY(!left.isEmpty() && !right.isEmpty());
        auto edgeA = converted.entity(converted.entity(edge).a).point,
             edgeB = converted.entity(converted.entity(edge).b).point;
        auto leftAt = converted.entity(left).point, rightAt = converted.entity(right).point;

        // Drawn geometry, placed with tool clicks.
        QVERIFY(d.edit(targetId));
        QVERIFY(d.show({50, -20}, {125, 45}));
        int ringRow = d.circle({75, -9}, {80, -9});
        QVERIFY(ringRow >= 0);
        auto ringId = d.id(ringRow);
        int onEdge = d.guidePoint({88, -3});
        QVERIFY(onEdge >= 0);
        auto onEdgeId = d.id(onEdge);
        auto range = sketch::curveRange(projected);
        double rayAt = range.first;
        for (int i = 0; i <= 400; ++i) {
            double u = range.first + (range.second - range.first) * i / 400;
            if (sketch::length(sketch::curveValue(converted, projected, u), {.097, .008}) <
                sketch::length(sketch::curveValue(converted, projected, rayAt), {.097, .008}))
                rayAt = u;
        }
        auto contact = sketch::curveValue(converted, projected, rayAt),
             along = sketch::curveDerivative(converted, projected, rayAt);
        double speed = std::hypot(along.x, along.y);
        if (along.x < 0)
            along = {-along.x, -along.y};
        sketch::Vec2 rayStart{contact.x * 1e3 + .5, contact.y * 1e3 + .5},
            rayEnd{contact.x * 1e3 + 15 * along.x / speed + 1,
                   contact.y * 1e3 + 15 * along.y / speed};
        auto rays = d.lines({rayStart, rayEnd});
        QCOMPARE(rays.size(), size_t(1));
        auto rayId = d.id(rays[0]);
        int level = d.guidePoint({120, 29}), under = d.guidePoint({91, 40});
        QVERIFY(level >= 0 && under >= 0);
        auto levelId = d.id(level), underId = d.id(under);
        sketch::Vec2 empty{115, -15};
        auto edgeMid = mm({(edgeA.x + edgeB.x) / 2, (edgeA.y + edgeB.y) / 2});
        // A point on the projected spline away from its control points and the drawn line.
        auto splineAt = mm(sketch::curveValue(converted, projected,
                                              range.first + (range.second - range.first) * .35));

        // A second Ctrl-click removes a pick; a third adds it back.
        d.pick("Select / drag");
        canvasClick(d, empty, Qt::NoModifier);
        canvasClick(d, {120, 29}, Qt::ControlModifier);
        canvasClick(d, mm(leftAt), Qt::ControlModifier);
        auto both = selectedIds(d);
        both.sort();
        auto expected = QStringList{left, levelId};
        expected.sort();
        QCOMPARE(both, expected);
        canvasClick(d, mm(leftAt), Qt::ControlModifier);
        QCOMPARE(selectedIds(d), QStringList{levelId});
        canvasClick(d, mm(leftAt), Qt::ShiftModifier);
        QCOMPARE(selectedIds(d).size(), qsizetype(2));
        // Converted members picked on the canvas are drawn selected like drawn ones.
        QVERIFY(d.canvas->selection().contains(left) && d.canvas->selection().contains(levelId));

        // Relations, every member picked on the canvas.
        QVERIFY(relatePicked(d, "Tangent", {{80, -9}, edgeMid}, {ringId, edge}, empty));
        QVERIFY(relatePicked(d, "Coincident", {{88, -3}, edgeMid}, {onEdgeId, edge}, empty));
        widget<QLineEdit>(s, "tangentContactA")->setText("0");
        widget<QLineEdit>(s, "tangentContactB")->setText(QString::number(rayAt, 'g', 17));
        QVERIFY(relatePicked(d, "Curve tangent",
                             {{(rayStart.x + rayEnd.x) / 2, (rayStart.y + rayEnd.y) / 2}, splineAt},
                             {rayId, spline}, empty));
        QVERIFY(relatePicked(d, "Horizontal", {{120, 29}, mm(leftAt)}, {levelId, left}, empty));
        QVERIFY(relatePicked(d, "Vertical", {{91, 40}, mm(rightAt)}, {underId, right}, empty));
        QVERIFY(d.solve(false));
        QVERIFY(d.finish());

        auto solved = sketchOf(s, targetId);
        // Pick order is operand order: the line first, then the projected spline.
        auto *rayTangent = constraint(solved, "CurveTangent", rayId, spline);
        QVERIFY(rayTangent);
        QVERIFY(touching(solved, *rayTangent));
        auto &ring = solved.entity(ringId);
        checkNear(offLine(solved.entity(ring.a).point, edgeA, edgeB), ring.radius, 1e-9);
        checkNear(offLine(solved.entity(onEdgeId).point, edgeA, edgeB), 0, 1e-9);
        checkNear(solved.entity(levelId).point.y, leftAt.y, 1e-9);
        checkNear(solved.entity(underId).point.x, rightAt.x, 1e-9);
        for (auto &pole : projected.poles)
            QVERIFY(sketch::length(solved.entity(pole).point, converted.entity(pole).point) <
                    1e-15);
        auto sketches = s.document().value("sketches").toArray();
        saveReopen(s, "picking-canvas", plate->volume, plate->volume * 1e-8);
        QCOMPARE(s.document().value("sketches").toArray(), sketches);
    }

    // A plate with a circular and an elliptical hole; their top edges are converted. A drawn
    // circle is Concentric and a drawn arc Coradial with the converted circle, and a drawn line
    // is Tangent to the converted ellipse, every member picked on the canvas.
    void canvasConicRelations() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        QVERIFY(d.show({-5, -35}, {65, 35}));
        QCOMPARE(d.lines({{0, 0}, {60, 0}, {60, 30}, {0, 30}, {0, 0}}).size(), size_t(4));
        QVERIFY(d.circle({15, 15}, {20, 15}) >= 0);
        int from = d.list->count();
        d.pick("Ellipse");
        QVERIFY(d.click({42, 15}) && d.click({50, 15}) && d.click({42, 19}));
        QCOMPARE(d.rows(from, "Ellipse").size(), size_t(1));
        QVERIFY(d.solve(false));
        auto base = d.finish();
        QVERIFY(base);
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, base->id);
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
        QVERIFY(previewAndAccept(s));
        auto plateId = intents(s)[0].toMap().value("id").toString();
        auto volume = measuredVolume(s);
        auto targetId = convertHoles(s, plateId);
        QVERIFY(!targetId.isEmpty());
        auto converted = sketchOf(s, targetId);
        QString circle, ellipse;
        for (auto &e : converted.entities) {
            if (e.kind == "Circle")
                circle = e.id;
            if (e.kind == "Ellipse")
                ellipse = e.id;
        }
        QVERIFY(!circle.isEmpty() && !ellipse.isEmpty());
        auto hole = converted.entity(converted.entity(circle).a).point;
        double holeRadius = converted.entity(circle).radius;
        auto &oval = converted.entity(ellipse);
        auto ovalCentre = converted.entity(oval.a).point;
        double minor = oval.radius,
               major =
                   std::hypot(sketch::length(ovalCentre, converted.entity(oval.b).point), minor);

        QVERIFY(d.edit(targetId));
        QVERIFY(d.show({-5, -35}, {65, 35}));
        int ringRow = d.circle({15, -12}, {21, -12});
        int arcRow = d.arc({5, -25}, {25, -25}, {15, -31});
        QVERIFY(ringRow >= 0 && arcRow >= 0);
        auto ringId = d.id(ringRow), arcId = d.id(arcRow);
        auto caps = d.lines({{35, 24}, {50, 25}});
        QCOMPARE(caps.size(), size_t(1));
        auto capId = d.id(caps[0]);
        sketch::Vec2 empty{55, -25};
        auto rim = mm({hole.x, hole.y + holeRadius}), left = mm({hole.x - holeRadius, hole.y});
        auto ovalLeft = mm({ovalCentre.x - major, ovalCentre.y});
        QVERIFY(relatePicked(d, "Concentric", {{21, -12}, rim}, {ringId, circle}, empty));
        QVERIFY(relatePicked(d, "Coradial", {{15, -31}, left}, {arcId, circle}, empty));
        QVERIFY(relatePicked(d, "Tangent", {{42.5, 24.5}, ovalLeft}, {capId, ellipse}, empty));
        QVERIFY(relatePicked(d, "Horizontal", {{42.5, 24.5}}, {capId}, empty));
        QVERIFY(d.solve(false));
        QVERIFY(d.finish());

        auto solved = sketchOf(s, targetId);
        auto &ring = solved.entity(ringId), &arc = solved.entity(arcId);
        QVERIFY(sketch::length(solved.entity(ring.a).point, hole) < 1e-9);
        QVERIFY(sketch::length(solved.entity(arc.a).point, hole) < 1e-9);
        checkNear(arc.radius, holeRadius, 1e-9);
        // In the ellipse's frame scaled to a unit circle, the line is at distance one.
        auto f = solved.entity(oval.b).point;
        double focal = sketch::length(ovalCentre, f), ax = (f.x - ovalCentre.x) / focal,
               ay = (f.y - ovalCentre.y) / focal;
        auto local = [&](sketch::Vec2 p) {
            double x = (p.x - ovalCentre.x) * ax + (p.y - ovalCentre.y) * ay,
                   y = -(p.x - ovalCentre.x) * ay + (p.y - ovalCentre.y) * ax;
            return sketch::Vec2{x / major, y / minor};
        };
        auto &cap = solved.entity(capId);
        auto p = local(solved.entity(cap.a).point), q = local(solved.entity(cap.b).point);
        checkNear(std::abs(p.x * q.y - p.y * q.x) / sketch::length(p, q), 1, 1e-9);
        // The projections did not move.
        QVERIFY(sketch::length(solved.entity(solved.entity(circle).a).point, hole) < 1e-15);
        QVERIFY(sketch::length(solved.entity(oval.a).point, ovalCentre) < 1e-15);
        auto sketches = s.document().value("sketches").toArray();
        saveReopen(s, "picking-conics", volume, volume * 1e-8);
        QCOMPARE(s.document().value("sketches").toArray(), sketches);
    }

    void viewportConversion() {
        if (!qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QSKIP("Viewport picking needs the 3D view's graphics: a native session");
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        auto plate = drawPlate(s, d);
        QVERIFY(plate);
        auto *v = s.window->sceneView();
        QVERIFY(wait([&] { return v->isValid(); }));
        s.window->command("view.Isometric")->trigger();
        QTest::qWait(50);
        auto &hump = plate->base.entity(plate->hump);
        auto top = [](sketch::Vec2 m) {
            return QVector3D(float(m.x * 1e3), float(m.y * 1e3), 10.f);
        };
        auto range = sketch::curveRange(hump);
        auto splinePoint =
            top(sketch::curveValue(plate->base, hump, (range.first + range.second) / 2));
        auto start = plate->base.entity(hump.poles.front()).point,
             end = plate->base.entity(hump.poles.back()).point;
        auto chordPoint = top({(start.x + end.x) / 2, (start.y + end.y) / 2});
        auto *filter = widget<QComboBox>(s, "selectionFilter");
        filter->setCurrentText("Edge");
        auto ctrlClick = [&](QVector3D at) {
            QTest::mouseClick(v, Qt::LeftButton, Qt::ControlModifier, v->project(at).toPoint());
            QTest::qWait(20);
        };
        ctrlClick(splinePoint);
        ctrlClick(chordPoint);
        QCOMPARE(v->picked().size(), qsizetype(2));
        // A second Ctrl-click on the straight edge removes it; a third adds it back.
        ctrlClick(chordPoint);
        QCOMPARE(v->picked().size(), qsizetype(1));
        ctrlClick(chordPoint);
        QCOMPARE(v->picked().size(), qsizetype(2));
        for (auto &p : v->picked())
            QCOMPARE(p.kind, QString("Edge"));
        filter->setCurrentText("Vertex");
        ctrlClick(top(start));
        QCOMPARE(v->picked().size(), qsizetype(3));
        QCOMPARE(v->picked().back().kind, QString("Vertex"));

        // Edit supports opens in Convert Entities with the three picks as exact sources.
        bool entered = false, applied = false;
        QString sourcesText;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *dialog) {
                entered = true;
                auto *status = dialog->findChild<QLabel *>("supportStatus");
                auto *list = dialog->findChild<QListWidget *>("supportSources");
                if (dialog->findChild<QComboBox *>("supportKind")->currentText() !=
                        "Convert Entities" ||
                    !wait([&] { return status->text().startsWith("Added"); })) {
                    qWarning() << "Picks not converted:" << status->text();
                    dialog->reject();
                    return;
                }
                sourcesText = status->text();
                if (list->count() != 3) {
                    dialog->reject();
                    return;
                }
                auto *target = dialog->findChild<QComboBox *>("supportTarget");
                target->setCurrentIndex(target->findData(QString()));
                applied = previewApply(dialog);
                if (!applied)
                    dialog->reject();
            },
            "supportEditor");
        s.window->command("supports.edit")->trigger();
        QVERIFY(entered && s.idle());
        QVERIFY2(applied, qPrintable(sourcesText + " / " + s.client->state().message));
        QVERIFY2(sourcesText.startsWith("Added 3 conversion source(s)"), qPrintable(sourcesText));
        auto supports = model::editableSupports(s.document());
        QCOMPARE(supports.conversions.size(), size_t(1));
        auto &conversion = supports.conversions[0];
        QCOMPARE(conversion.sources.size(), size_t(3));
        QStringList roles;
        for (auto &r : conversion.sources) {
            roles.append(r.role);
            QCOMPARE(r.object, plate->plate);
            QVERIFY(!r.topology.isEmpty());
        }
        QCOMPARE(roles, (QStringList{"Edge", "Edge", "Vertex"}));
        auto converted = sketchOf(s, conversion.sketch);
        int splines = 0, lines = 0;
        bool vertexFound = false;
        for (auto &e : converted.entities) {
            splines += e.kind == "Spline";
            lines += e.kind == "Line";
            if (e.kind == "Point" && sketch::length(e.point, start) < 1e-9)
                vertexFound = true;
        }
        QCOMPARE(splines, 1);
        QCOMPARE(lines, 1);
        QVERIFY(vertexFound);
        // The applied conversion used the picks up; a plain click then picks one edge.
        QVERIFY(v->picked().empty());
        filter->setCurrentText("Edge");
        QTest::mouseClick(v, Qt::LeftButton, Qt::NoModifier, v->project(chordPoint).toPoint());
        QTest::qWait(20);
        QCOMPARE(v->picked().size(), qsizetype(1));

        // A face as the source, as in SOLIDWORKS: a plain click on the top face selects it for
        // the workspace without a Convert pick; Ctrl-click adds it, and Convert Entities
        // converts the face's outer edges: the spline and the straight edge.
        filter->setCurrentText("Face");
        auto inside = top({.080, .012});
        QTest::mouseClick(v, Qt::LeftButton, Qt::NoModifier, v->project(inside).toPoint());
        QTest::qWait(20);
        QVERIFY(v->picked().empty());
        ctrlClick(inside);
        QCOMPARE(v->picked().size(), qsizetype(1));
        QCOMPARE(v->picked().back().kind, QString("Face"));
        entered = applied = false;
        sourcesText.clear();
        auto faceModal = test::whenModal(
            s.window.get(),
            [&](QDialog *dialog) {
                entered = true;
                auto *status = dialog->findChild<QLabel *>("supportStatus");
                if (!wait([&] { return status->text().startsWith("Added"); })) {
                    qWarning() << "Face pick not converted:" << status->text();
                    dialog->reject();
                    return;
                }
                sourcesText = status->text();
                auto *target = dialog->findChild<QComboBox *>("supportTarget");
                target->setCurrentIndex(target->findData(QString()));
                applied = previewApply(dialog);
                if (!applied)
                    dialog->reject();
            },
            "supportEditor");
        s.window->command("supports.edit")->trigger();
        QVERIFY(entered && s.idle());
        QVERIFY2(applied, qPrintable(sourcesText + " / " + s.client->state().message));
        QVERIFY2(sourcesText.startsWith("Added 1 conversion source(s)"), qPrintable(sourcesText));
        supports = model::editableSupports(s.document());
        QCOMPARE(supports.conversions.size(), size_t(2));
        auto &byFace = supports.conversions[1];
        QCOMPARE(byFace.sources.size(), size_t(1));
        QCOMPARE(byFace.sources[0].role, QString("Face"));
        QCOMPARE(byFace.sources[0].object, plate->plate);
        auto outline = sketchOf(s, byFace.sketch);
        splines = lines = 0;
        for (auto &e : outline.entities) {
            splines += e.kind == "Spline";
            lines += e.kind == "Line";
        }
        QCOMPARE(splines, 1);
        QCOMPARE(lines, 1);
        QVERIFY(v->picked().empty());
    }
    // Convert Entities while sketching: clicks on the sketch canvas that hit no sketch entity
    // reach the model edges under it, and the sketch's Convert Entities converts them into
    // the edited sketch, with what was drawn before. Editing then resumes.
    void sketchModeConversion() {
        if (!qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QSKIP("Viewport picking needs the 3D view's graphics: a native session");
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        auto plate = drawPlate(s, d);
        QVERIFY(plate);
        auto *v = s.window->sceneView();
        auto &hump = plate->base.entity(plate->hump);
        auto range = sketch::curveRange(hump);
        auto onSpline = mm(sketch::curveValue(plate->base, hump, (range.first + range.second) / 2));
        auto start = plate->base.entity(hump.poles.front()).point,
             end = plate->base.entity(hump.poles.back()).point;
        auto onChord = mm({(start.x * 3 + end.x) / 4, (start.y * 3 + end.y) / 4});

        // A new sketch on the plate's bottom plane; a line is drawn first.
        QVERIFY(d.begin("XY"));
        QVERIFY(d.show({50, -30}, {110, 40}));
        auto drawn = d.lines({{60, -20}, {100, -18}});
        QCOMPARE(drawn.size(), size_t(1));
        auto drawnId = d.id(drawn[0]);
        widget<QComboBox>(s, "selectionFilter")->setCurrentText("Edge");
        d.pick("Select / drag");
        // A plain click picks the straight edge; Ctrl-click adds the spline edge, a second
        // Ctrl-click removes it and a third adds it back. The sketch selection stays empty.
        canvasClick(d, onChord, Qt::NoModifier);
        QCOMPARE(v->picked().size(), qsizetype(1));
        canvasClick(d, onSpline, Qt::ControlModifier);
        QCOMPARE(v->picked().size(), qsizetype(2));
        canvasClick(d, onSpline, Qt::ControlModifier);
        QCOMPARE(v->picked().size(), qsizetype(1));
        canvasClick(d, onSpline, Qt::ControlModifier);
        QCOMPARE(v->picked().size(), qsizetype(2));
        for (auto &p : v->picked())
            QCOMPARE(p.kind, QString("Edge"));
        QVERIFY(d.list->selectedItems().empty());

        bool entered = false, applied = false;
        QString sourcesText, target;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *dialog) {
                entered = true;
                auto *status = dialog->findChild<QLabel *>("supportStatus");
                if (!wait([&] { return status->text().startsWith("Added"); })) {
                    qWarning() << "Sketch picks not converted:" << status->text();
                    dialog->reject();
                    return;
                }
                sourcesText = status->text();
                target = dialog->findChild<QComboBox *>("supportTarget")->currentData().toString();
                applied = previewApply(dialog);
                if (!applied)
                    dialog->reject();
            },
            "supportEditor");
        auto *convert = widget<QPushButton>(s, "sketchConvertEntities");
        QVERIFY(convert->isVisible() && convert->isEnabled());
        QTest::mouseClick(convert, Qt::LeftButton);
        QVERIFY(entered && s.idle());
        QVERIFY2(applied, qPrintable(sourcesText + " / " + s.client->state().message));
        QVERIFY2(sourcesText.startsWith("Added 2 conversion source(s)"), qPrintable(sourcesText));
        QVERIFY(v->picked().empty());
        // Editing resumes on the same sketch, now with the converted members.
        QVERIFY(wait([&] { return d.panel->active() && rowOf(d, drawnId) >= 0; }));
        auto supports = model::editableSupports(s.document());
        QCOMPARE(supports.conversions.size(), size_t(1));
        QCOMPARE(supports.conversions[0].sketch, target);
        auto converted = sketchOf(s, target);
        int splines = 0, lines = 0;
        QString edge;
        for (auto &e : converted.entities) {
            splines += e.kind == "Spline";
            if (e.kind == "Line" && e.id != drawnId) {
                ++lines;
                edge = e.id;
            }
        }
        QCOMPARE(splines, 1);
        QCOMPARE(lines, 1);
        // The drawn line becomes Parallel to the converted edge, then the sketch is finished.
        QVERIFY(d.relate("Parallel", {rowOf(d, drawnId), rowOf(d, edge)}));
        QVERIFY(d.solve(false));
        QVERIFY(d.finish());
        auto solved = sketchOf(s, target);
        auto &a = solved.entity(drawnId), &b = solved.entity(edge);
        auto a0 = solved.entity(a.a).point, a1 = solved.entity(a.b).point,
             b0 = solved.entity(b.a).point, b1 = solved.entity(b.b).point;
        double ux = a1.x - a0.x, uy = a1.y - a0.y, wx = b1.x - b0.x, wy = b1.y - b0.y;
        checkNear((ux * wy - uy * wx) / (std::hypot(ux, uy) * std::hypot(wx, wy)), 0, 1e-9);
    }
};

int main(int argc, char **argv) {
    return cm5_native::run<PickingNative>(argc, argv);
}
#include "picking_native.moc"
