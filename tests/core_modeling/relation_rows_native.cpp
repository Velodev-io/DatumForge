// CM1 relation rows CM-258 to CM-263, natively. Geometry is drawn with tool clicks, relation
// members are picked with Ctrl/Cmd-click on the sketch canvas, and nothing is seeded.
//
// lineRelations (CM-258, CM-259, CM-260): on a plain sketch, two lines made Horizontal
// together and one Vertical (T4 p13 "one or more lines"), a centerline Vertical, two points
// Horizontal, two lines Parallel, two Perpendicular, two Equal (T4 p14, p17), and a line
// Parallel and Equal to the centerline.
//
// projectedOperands (CM-258, CM-259, CM-260): a plate is drawn and extruded; a datum plane
// and a datum axis are made in Reference Geometry. Convert Entities projects the plate's
// slanted top edge, the plane (edge-on), the axis and the top line of the plate's sketch into
// a new sketch. Drawn lines are then related to them with canvas picks: Parallel,
// Perpendicular and Equal to the projected edge, Collinear with the plane's trace, Parallel to
// the axis trace, Horizontal with the axis trace, Vertical with the plane's trace and
// Collinear with the other sketch's line. Relations of converted members alone, and
// Horizontal with the slanted projected edge, are refused.
//
// relationManagement (CM-261): the Existing Relations list of a canvas selection, Delete of
// one relation, Undo and Redo, Delete All, and the Display/Delete Relations dialog from the
// CommandManager: all relations with entities and status, the selection's relations, and
// deletion of the rows chosen, applied on OK.
//
// popupToolbar (CM-262): after Ctrl-clicking two lines, then two points, on the canvas and
// resting the pointer, the pop-up toolbar offers exactly the relations the PropertyManager
// list enables (Make Collinear for lines, Make Horizontal and Merge Points for points). A
// toolbar button adds the relation; moving the pointer away hides the toolbar.
//
// perimeterCircle (CM-263): the Perimeter Circle tool's three clicks; a circle through three
// free clicks, one through an existing point, and one tangent to three clicked lines.
#include "NativeCM5.hpp"
#include "render/SketchView.hpp"
#include <QMenu>
#include <QRegularExpression>
#include <QStandardItemModel>
#include <QToolButton>
#include <QTreeWidget>

using namespace cad;
using namespace cm5_native;

namespace {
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
void canvasClick(Drawing &d, sketch::Vec2 mm, Qt::KeyboardModifiers modifiers) {
    auto at = d.canvas->screen({mm.x * 1e-3, mm.y * 1e-3}).toPoint();
    QTest::mouseClick(d.canvas, Qt::LeftButton, modifiers, at);
}
// A plain click on empty space, then Ctrl/Cmd-clicks at each position. True when exactly
// `expected` is selected.
bool pickOnCanvas(Drawing &d, const std::vector<sketch::Vec2> &at, const QStringList &expected,
                  sketch::Vec2 empty) {
    d.pick("Select / drag");
    canvasClick(d, empty, Qt::NoModifier);
    for (auto p : at)
        canvasClick(d, p, Qt::ControlModifier);
    auto chosen = selectedIds(d);
    if (chosen.size() != expected.size() ||
        !std::all_of(expected.begin(), expected.end(),
                     [&](auto &id) { return chosen.contains(id); })) {
        qWarning() << "Canvas picks selected" << chosen << "expected" << expected;
        return false;
    }
    return true;
}
int relationRow(QComboBox *relation, const QString &kind) {
    int i = relation->findData(kind);
    return i >= 0 ? i : relation->findText(kind);
}
bool rowEnabled(QComboBox *relation, const QString &kind) {
    auto *model = qobject_cast<QStandardItemModel *>(relation->model());
    int i = relationRow(relation, kind);
    return i >= 0 && model->item(i)->isEnabled();
}
QString rowReason(QComboBox *relation, const QString &kind) {
    return relation->itemData(relationRow(relation, kind), Qt::ToolTipRole).toString();
}
// Picks on the canvas and adds the relation from the PropertyManager list.
bool relatePicked(Drawing &d, const QString &kind, const std::vector<sketch::Vec2> &at,
                  const QStringList &expected, sketch::Vec2 empty) {
    if (!pickOnCanvas(d, at, expected, empty))
        return false;
    auto *relation = widget<QComboBox>(d.s, "sketchRelation");
    relation->setCurrentIndex(relationRow(relation, kind));
    auto *add = widget<QPushButton>(d.s, "addSketchConstraint");
    if (!add->isEnabled()) {
        qWarning() << "Relation refused:" << kind << rowReason(relation, kind);
        return false;
    }
    int before = widget<QListWidget>(d.s, "sketchConstraints")->count();
    add->click();
    return widget<QListWidget>(d.s, "sketchConstraints")->count() > before;
}
// Picks on the canvas; true when the relation list refuses `kind` with `reason`.
bool refusedPicked(Drawing &d, const QString &kind, const std::vector<sketch::Vec2> &at,
                   const QStringList &expected, sketch::Vec2 empty, const QString &reason) {
    if (!pickOnCanvas(d, at, expected, empty))
        return false;
    auto *relation = widget<QComboBox>(d.s, "sketchRelation");
    if (rowEnabled(relation, kind) || !rowReason(relation, kind).contains(reason)) {
        qWarning() << "Expected" << kind << "refused with" << reason << "got"
                   << rowReason(relation, kind);
        return false;
    }
    return true;
}
std::vector<const sketch::Constraint *> constraintsOf(const sketch::Sketch &s, const QString &kind,
                                                      const QString &entity) {
    std::vector<const sketch::Constraint *> found;
    for (auto &c : s.constraints)
        if (c.kind == kind && (c.a == entity || c.b == entity))
            found.push_back(&c);
    return found;
}
sketch::Vec2 direction(const sketch::Sketch &s, const QString &line) {
    auto &e = s.entity(line);
    auto a = s.entity(e.a).point, b = s.entity(e.b).point;
    double l = sketch::length(a, b);
    return {(b.x - a.x) / l, (b.y - a.y) / l};
}
double cross(sketch::Vec2 u, sketch::Vec2 v) {
    return u.x * v.y - u.y * v.x;
}
double dot(sketch::Vec2 u, sketch::Vec2 v) {
    return u.x * v.x + u.y * v.y;
}
double lineLength(const sketch::Sketch &s, const QString &line) {
    auto &e = s.entity(line);
    return sketch::length(s.entity(e.a).point, s.entity(e.b).point);
}
double offLine(sketch::Vec2 p, sketch::Vec2 a, sketch::Vec2 b) {
    return std::abs((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)) / sketch::length(a, b);
}
double offLine(const sketch::Sketch &s, sketch::Vec2 p, const QString &line) {
    auto &e = s.entity(line);
    return offLine(p, s.entity(e.a).point, s.entity(e.b).point);
}
sketch::Vec2 mm(sketch::Vec2 m) {
    return {m.x * 1e3, m.y * 1e3};
}
sketch::Vec2 middle(const sketch::Sketch &s, const QString &line) {
    auto &e = s.entity(line);
    auto a = s.entity(e.a).point, b = s.entity(e.b).point;
    return mm({(a.x + b.x) / 2, (a.y + b.y) / 2});
}
bool previewApply(QDialog *dialog) {
    auto *preview = dialog->findChild<QPushButton *>("supportPreview");
    if (!wait([&] { return preview->isEnabled(); }))
        return false;
    QTest::mouseClick(preview, Qt::LeftButton);
    auto *apply = dialog->findChild<QPushButton *>("supportApply");
    if (!wait([&] { return apply->isEnabled(); })) {
        qWarning() << "Support preview refused:"
                   << dialog->findChild<QLabel *>("supportStatus")->text();
        return false;
    }
    QTest::mouseClick(apply, Qt::LeftButton);
    return wait([&] { return !dialog->isVisible(); });
}
// Reference Geometry: a principal datum plane or axis.
bool principalDatum(SessionCM5 &s, const QString &kind, const QString &which) {
    bool applied = false;
    auto modal = test::whenModal(
        s.window.get(),
        [&](QDialog *dialog) {
            dialog->findChild<QComboBox *>("supportKind")->setCurrentText(kind);
            dialog->findChild<QComboBox *>("supportMode")->setCurrentText("Principal");
            dialog->findChild<QComboBox *>("supportPrincipal")->setCurrentText(which);
            applied = previewApply(dialog);
            if (!applied)
                dialog->reject();
        },
        "supportEditor");
    s.window->command("supports.edit")->trigger();
    return s.idle() && applied;
}
// The candidate of a source of `type` whose centre is nearest `centre` (metres), within
// 1 mm: the drawn corners sit on whole pixels, a fraction of a millimetre from round values.
bool chooseAt(SessionCM5 &s, QDialog *d, int row, const QString &type, sketch::Vec3 centre) {
    auto *sources = d->findChild<QListWidget *>("supportSources");
    sources->setCurrentRow(row);
    auto *inspect = d->findChild<QPushButton *>("supportInspect0");
    wait([&] { return inspect->isEnabled(); });
    QSignalSpy spy(s.client, &Client::supportReferenceResolution);
    inspect->click();
    if (!wait([&] { return !spy.empty() && !s.client->outstanding(); })) {
        qWarning() << "Inspect gave no candidates";
        return false;
    }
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
    if (chosen.empty() || index < 0)
        return false;
    choices->setCurrentIndex(index);
    return true;
}
// Convert Entities into a new sketch: the plate's slanted top edge, the datum plane, the
// datum axis and a line of the plate's sketch, each added from the first reference box.
QString convertSources(SessionCM5 &s, const QString &plate, const QString &plane,
                       const QString &axis, const QString &sketchId, const QString &lineId) {
    bool applied = false;
    auto modal = test::whenModal(
        s.window.get(),
        [&](QDialog *dialog) {
            dialog->findChild<QComboBox *>("supportKind")->setCurrentText("Convert Entities");
            auto *target = dialog->findChild<QComboBox *>("supportTarget");
            target->setCurrentIndex(target->findData(QString()));
            auto *box0 = dialog->findChild<QComboBox *>("supportReference0");
            auto add = [&](const QString &object, const QString &role, const QString &entity = {}) {
                int row = -1;
                for (int i = 0; i < box0->count(); ++i) {
                    auto m = box0->itemData(i).value<QCborMap>();
                    if (m.value("object") == object && m.value("role") == role &&
                        (entity.isEmpty() || m.value("entity") == entity))
                        row = i;
                }
                if (row < 0) {
                    qWarning() << "No reference" << object << role;
                    return false;
                }
                box0->setCurrentIndex(row);
                auto *addSource = dialog->findChild<QPushButton *>("supportAddSource");
                if (!wait([&] { return addSource->isEnabled(); })) {
                    qWarning() << "Add source disabled for" << role;
                    return false;
                }
                addSource->click();
                return true;
            };
            // The edge's exact choice is inspected while it is the current reference.
            if (!add(plate, "Edge") || !chooseAt(s, dialog, 0, "Line", {.045, .0125, .01}) ||
                !add(plane, "Plane") || !add(axis, "Axis") || !add(sketchId, "Curve", lineId)) {
                qWarning() << "Conversion sources not chosen:"
                           << dialog->findChild<QLabel *>("supportStatus")->text();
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
// The pop-up toolbar's buttons, by relation kind.
QStringList popupKinds(SketchPanel *panel) {
    QStringList kinds;
    auto *popup = panel->canvas()->findChild<QFrame *>("sketchRelationPopup");
    if (!popup || !popup->isVisible())
        return kinds;
    for (auto *button : popup->findChildren<QToolButton *>())
        kinds << button->objectName().mid(QString("relationPopup").size());
    return kinds;
}
const QStringList toolbarKinds{"Horizontal",    "Vertical",   "Collinear", "Parallel",
                               "Perpendicular", "Tangent",    "Equal",     "Coincident",
                               "Midpoint",      "Concentric", "Coradial",  "Symmetric",
                               "Intersection",  "Merge",      "Fixed"};
// The toolbar offers exactly the kinds the PropertyManager list enables.
bool sameAsList(Drawing &d, const QStringList &offered) {
    auto *relation = widget<QComboBox>(d.s, "sketchRelation");
    for (auto &kind : toolbarKinds)
        if (rowEnabled(relation, kind) != offered.contains(kind)) {
            qWarning() << "Toolbar and list differ on" << kind << offered;
            return false;
        }
    return true;
}
void hoverAt(SketchView *canvas, QPoint at) {
    QMouseEvent move(QEvent::MouseMove, at, canvas->mapToGlobal(at), Qt::NoButton, Qt::NoButton,
                     Qt::NoModifier);
    QApplication::sendEvent(canvas, &move);
}
} // namespace

class RelationRowsNative : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }

    void lineRelations() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        QVERIFY(d.show({-10, -10}, {130, 90}));
        auto line = [&](sketch::Vec2 a, sketch::Vec2 b, bool centerline = false) {
            auto rows = d.lines({a, b}, centerline);
            return rows.size() == 1 ? d.id(rows[0]) : QString();
        };
        auto low = line({0, 0}, {30, 8}), high = line({0, 20}, {30, 31});
        auto upright = line({45, 0}, {50, 30}), center = line({60, 0}, {66, 30}, true);
        auto first = line({80, 0}, {110, 10}), second = line({80, 25}, {105, 40});
        auto across = line({80, 55}, {100, 75}), short1 = line({0, 50}, {20, 58}),
             long1 = line({0, 70}, {40, 80}), beside = line({50, 45}, {56, 70});
        for (auto id : {low, high, upright, center, first, second, across, short1, long1, beside})
            QVERIFY(!id.isEmpty());
        int p = d.guidePoint({120, 5}), q = d.guidePoint({125, 20});
        QVERIFY(p >= 0 && q >= 0);
        auto pId = d.id(p), qId = d.id(q);
        sketch::Vec2 empty{70, 85};
        QVERIFY(relatePicked(d, "Horizontal", {{15, 4}, {15, 25.5}}, {low, high}, empty));
        QVERIFY(relatePicked(d, "Vertical", {{47.5, 15}}, {upright}, empty));
        QVERIFY(relatePicked(d, "Vertical", {{63, 15}}, {center}, empty));
        QVERIFY(relatePicked(d, "Horizontal", {{120, 5}, {125, 20}}, {pId, qId}, empty));
        QVERIFY(relatePicked(d, "Parallel", {{95, 5}, {92.5, 32.5}}, {first, second}, empty));
        QVERIFY(relatePicked(d, "Perpendicular", {{95, 5}, {90, 65}}, {first, across}, empty));
        QVERIFY(relatePicked(d, "Equal", {{10, 54}, {20, 75}}, {short1, long1}, empty));
        // A line with the centerline: Parallel and Equal.
        QVERIFY(relatePicked(d, "Parallel", {{53, 57.5}, {63, 15}}, {beside, center}, empty));
        QVERIFY(relatePicked(d, "Equal", {{53, 57.5}, {63, 15}}, {beside, center}, empty));
        QVERIFY(d.solve(false));
        auto done = d.finish();
        QVERIFY(done);
        auto &sk = *done;
        // Two lines made Horizontal together: one relation each.
        QCOMPARE(constraintsOf(sk, "Horizontal", low).size(), size_t(1));
        QCOMPARE(constraintsOf(sk, "Horizontal", high).size(), size_t(1));
        for (auto id : {low, high})
            checkNear(direction(sk, id).y, 0, 1e-9);
        for (auto id : {upright, center})
            checkNear(direction(sk, id).x, 0, 1e-9);
        QVERIFY(sk.entity(center).construction);
        checkNear(sk.entity(pId).point.y, sk.entity(qId).point.y, 1e-12);
        checkNear(cross(direction(sk, first), direction(sk, second)), 0, 1e-9);
        checkNear(dot(direction(sk, first), direction(sk, across)), 0, 1e-9);
        checkNear(lineLength(sk, short1), lineLength(sk, long1), 1e-9);
        checkNear(cross(direction(sk, beside), direction(sk, center)), 0, 1e-9);
        checkNear(lineLength(sk, beside), lineLength(sk, center), 1e-9);
        saveReopen(s, "relation-rows-lines", measuredVolume(s),
                   1e-12); // No solid: the same answer.
        QCOMPARE(sketchOf(s, sk.id).constraints.size(), sk.constraints.size());
    }

    void projectedOperands() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        // A plate with a slanted side from (40, 0) to (50, 25) mm, extruded 10 mm.
        QVERIFY(d.begin("XY"));
        QVERIFY(d.show({-10, -10}, {60, 35}));
        QCOMPARE(d.lines({{0, 0}, {40, 0}, {50, 25}, {0, 25}, {0, 0}}).size(), size_t(4));
        QVERIFY(d.solve(false));
        auto base = d.finish();
        QVERIFY(base);
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, base->id);
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
        QVERIFY(previewAndAccept(s));
        auto plate = intents(s)[0].toMap().value("id").toString();
        auto volume = measuredVolume(s);
        // Reference Geometry: the Right plane and the X axis as datums.
        QVERIFY(principalDatum(s, "Datum plane", "YZ"));
        QVERIFY(principalDatum(s, "Datum axis", "X"));
        QString planeId, axisId;
        for (auto &datum : model::editableSupports(s.document()).datums)
            (datum.kind == "DatumPlane" ? planeId : axisId) = datum.id;
        QVERIFY(!planeId.isEmpty() && !axisId.isEmpty());
        // The plate sketch's top line, from (50, 25) to (0, 25) mm: a line of another sketch.
        QString topLine;
        for (auto &e : base->entities)
            if (e.kind == "Line" && base->entity(e.a).point.y > .02 &&
                base->entity(e.b).point.y > .02)
                topLine = e.id;
        QVERIFY(!topLine.isEmpty());
        auto targetId = convertSources(s, plate, planeId, axisId, base->id, topLine);
        QVERIFY(!targetId.isEmpty());
        auto conversion = model::editableSupports(s.document()).conversions[0];
        QCOMPARE(conversion.version(), 5);
        auto converted = sketchOf(s, targetId);
        QString edge, trace, axisTrace, external;
        for (auto &e : converted.entities) {
            if (e.kind != "Line")
                continue;
            auto a = converted.entity(e.a).point, b = converted.entity(e.b).point;
            if (a.y > .02 && b.y > .02)
                external = e.id;
            else if (std::abs(a.x) < 1e-12 && std::abs(b.x) < 1e-12)
                trace = e.id;
            else if (std::abs(a.y) < 1e-12 && std::abs(b.y) < 1e-12)
                axisTrace = e.id;
            else
                edge = e.id;
        }
        QVERIFY(!edge.isEmpty() && !trace.isEmpty() && !axisTrace.isEmpty() && !external.isEmpty());
        checkNear(lineLength(converted, trace), .1, 1e-12);
        checkNear(lineLength(converted, axisTrace), .1, 1e-12);
        // The projected edge's ends are the drawn plate's slanted corners.
        for (auto end : {converted.entity(edge).a, converted.entity(edge).b})
            QVERIFY(std::any_of(base->entities.begin(), base->entities.end(), [&](auto &e) {
                return e.kind == "Point" &&
                       sketch::length(e.point, converted.entity(end).point) < 1e-12 &&
                       e.point.x > .03;
            }));

        QVERIFY(d.edit(targetId));
        QVERIFY(d.show({-60, -60}, {100, 60}));
        auto line = [&](sketch::Vec2 a, sketch::Vec2 b) {
            auto rows = d.lines({a, b});
            return rows.size() == 1 ? d.id(rows[0]) : QString();
        };
        auto along = line({65, 5}, {72, 30}), square = line({60, 45}, {85, 40}),
             same = line({20, -40}, {45, -30}), onPlane = line({-15, 15}, {-12, 40}),
             level = line({-45, -20}, {-25, -14}), flat = line({55, -20}, {80, -12}),
             upright = line({-40, 20}, {-36, 45}), onTop = line({10, 45}, {35, 52});
        for (auto id : {along, square, same, onPlane, level, flat, upright, onTop})
            QVERIFY(!id.isEmpty());
        auto edgeAt = middle(converted, edge);
        sketch::Vec2 traceAt{0, 35}, axisAt{-30, 0}, empty{90, 55};
        // Converted members alone cannot move; a slanted projected edge cannot be
        // Horizontal.
        QVERIFY(refusedPicked(d, "Horizontal", {edgeAt}, {edge}, empty, "cannot move"));
        QVERIFY(
            refusedPicked(d, "Parallel", {edgeAt, traceAt}, {edge, trace}, empty, "cannot move"));
        QVERIFY(refusedPicked(d, "Horizontal", {{68.5, 17.5}, edgeAt}, {along, edge}, empty,
                              "not horizontal cannot move"));
        // The projected edge as a line operand.
        QVERIFY(relatePicked(d, "Parallel", {{68.5, 17.5}, edgeAt}, {along, edge}, empty));
        QVERIFY(relatePicked(d, "Perpendicular", {{72.5, 42.5}, edgeAt}, {square, edge}, empty));
        QVERIFY(relatePicked(d, "Equal", {{32.5, -35}, edgeAt}, {same, edge}, empty));
        // The plane's trace and the axis trace act as lines.
        QVERIFY(relatePicked(d, "Collinear", {{-13.5, 27.5}, traceAt}, {onPlane, trace}, empty));
        QVERIFY(relatePicked(d, "Parallel", {{-35, -17}, axisAt}, {level, axisTrace}, empty));
        QVERIFY(relatePicked(d, "Horizontal", {{67.5, -16}, axisAt}, {flat, axisTrace}, empty));
        QVERIFY(relatePicked(d, "Vertical", {{-38, 32.5}, traceAt}, {upright, trace}, empty));
        // A line of another sketch acts as a line too.
        QVERIFY(relatePicked(d, "Collinear", {{22.5, 48.5}, {20, 25}}, {onTop, external}, empty));
        QVERIFY(d.solve(false));
        // Existing Relations of the flat line and the axis trace after the solve: the axis
        // trace's own Horizontal is already true, and its Fixed ends do not conflict.
        d.list->clearSelection();
        for (int i = 0; i < d.list->count(); ++i)
            if (d.id(i) == flat || d.id(i) == axisTrace)
                d.list->item(i)->setSelected(true);
        auto *existing = widget<QListWidget>(s, "sketchExistingRelations");
        QStringList statuses;
        for (int i = 0; i < existing->count(); ++i)
            statuses << existing->item(i)->text();
        // Parallel (level, axis trace), Horizontal (flat) and Horizontal (axis trace), all
        // reported Satisfied by the solve.
        QCOMPARE(statuses.size(), qsizetype(3));
        QCOMPARE(statuses.filter(QRegularExpression("^Horizontal · Line \\d+ · Satisfied$")).size(),
                 qsizetype(2));
        QVERIFY2(std::all_of(statuses.begin(), statuses.end(),
                             [](auto &t) { return t.endsWith("· Satisfied"); }),
                 qPrintable(statuses.join(" / ")));
        QVERIFY(d.finish());

        auto sk = sketchOf(s, targetId);
        auto edgeDirection = direction(sk, edge);
        checkNear(cross(direction(sk, along), edgeDirection), 0, 1e-9);
        checkNear(dot(direction(sk, square), edgeDirection), 0, 1e-9);
        checkNear(lineLength(sk, same), lineLength(converted, edge), 1e-9);
        auto &onPlaneLine = sk.entity(onPlane);
        checkNear(sk.entity(onPlaneLine.a).point.x, 0, 1e-9);
        checkNear(sk.entity(onPlaneLine.b).point.x, 0, 1e-9);
        checkNear(direction(sk, level).y, 0, 1e-9);
        checkNear(direction(sk, flat).y, 0, 1e-9);
        checkNear(direction(sk, upright).x, 0, 1e-9);
        for (auto end : {sk.entity(onTop).a, sk.entity(onTop).b})
            checkNear(offLine(sk, sk.entity(end).point, external), 0, 1e-9);
        // The converted members did not move.
        for (auto &e : converted.entities)
            if (e.kind == "Point")
                QVERIFY(sketch::length(sk.entity(e.id).point, e.point) < 1e-15);
        auto sketches = s.document().value("sketches").toArray();
        saveReopen(s, "relation-rows-projected", volume, volume * 1e-8);
        QCOMPARE(s.document().value("sketches").toArray(), sketches);
        QCOMPARE(model::editableSupports(s.document()).conversions[0].version(), 5);
    }

    void relationManagement() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        QVERIFY(d.show({-10, -10}, {90, 70}));
        auto line = [&](sketch::Vec2 a, sketch::Vec2 b) {
            auto rows = d.lines({a, b});
            return rows.size() == 1 ? d.id(rows[0]) : QString();
        };
        auto one = line({0, 0}, {30, 6}), two = line({0, 25}, {30, 35}),
             three = line({50, 0}, {70, 30});
        sketch::Vec2 empty{80, 60}, oneAt{15, 3}, twoAt{15, 30}, threeAt{60, 15};
        QVERIFY(relatePicked(d, "Horizontal", {oneAt}, {one}, empty));
        QVERIFY(relatePicked(d, "Parallel", {oneAt, twoAt}, {one, two}, empty));
        QVERIFY(relatePicked(d, "Equal", {twoAt, threeAt}, {two, three}, empty));
        QVERIFY(relatePicked(d, "Vertical", {threeAt}, {three}, empty));
        auto *existing = widget<QListWidget>(s, "sketchExistingRelations");
        auto *remove = widget<QPushButton>(s, "deleteExistingRelation");
        auto *removeAll = widget<QPushButton>(s, "deleteAllExistingRelations");
        auto count = [&] { return widget<QListWidget>(s, "sketchConstraints")->count(); };
        auto listed = [&] {
            QStringList labels;
            for (int i = 0; i < existing->count(); ++i)
                labels << existing->item(i)->text();
            return labels;
        };
        // A plain canvas click on line one: its relations, with their status.
        d.pick("Select / drag");
        canvasClick(d, oneAt, Qt::NoModifier);
        QCOMPARE(selectedIds(d), QStringList{one});
        QCOMPARE(existing->count(), 2);
        QVERIFY(listed()[0].startsWith("Horizontal") && listed()[1].startsWith("Parallel"));
        for (auto &label : listed())
            QVERIFY2(label.contains("Satisfied"), qPrintable(label));
        // Delete the Horizontal relation: one draft edit, undone and redone.
        int all = count();
        existing->item(0)->setSelected(true);
        QVERIFY(remove->isEnabled());
        remove->click();
        QCOMPARE(count(), all - 1);
        QCOMPARE(existing->count(), 1);
        d.panel->undoDraftEdit();
        QCOMPARE(count(), all);
        d.panel->redoDraftEdit();
        QCOMPARE(count(), all - 1);
        // Delete All on line two's relations: Parallel and Equal.
        canvasClick(d, twoAt, Qt::NoModifier);
        QCOMPARE(existing->count(), 2);
        removeAll->click();
        QCOMPARE(count(), all - 3);
        QCOMPARE(existing->count(), 0);
        QVERIFY(!removeAll->isEnabled());
        d.panel->undoDraftEdit();
        QCOMPARE(count(), all - 1);

        // Display/Delete Relations from the CommandManager.
        auto *command = s.window->command("sketch.displayRelations");
        QVERIFY(command->isEnabled());
        canvasClick(d, threeAt, Qt::NoModifier);
        QStringList allRows, selectedRows;
        bool sawStatus = false;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *dialog) {
                auto *filter = dialog->findChild<QComboBox *>("displayRelationsFilter");
                auto *table = dialog->findChild<QTreeWidget *>("displayRelationsList");
                auto rows = [&] {
                    QStringList r;
                    for (int i = 0; i < table->topLevelItemCount(); ++i) {
                        auto *item = table->topLevelItem(i);
                        r << item->text(0) + " | " + item->text(1) + " | " + item->text(2);
                    }
                    return r;
                };
                // With a selection the dialog opens on its relations.
                selectedRows = rows();
                filter->setCurrentIndex(0);
                allRows = rows();
                sawStatus = std::all_of(allRows.begin(), allRows.end(),
                                        [](auto &r) { return r.endsWith("| Satisfied"); });
                // Delete the Equal row, then confirm with OK.
                for (int i = 0; i < table->topLevelItemCount(); ++i)
                    table->topLevelItem(i)->setSelected(table->topLevelItem(i)->text(0) == "Equal");
                dialog->findChild<QPushButton *>("displayRelationsDelete")->click();
                if (rows().size() != allRows.size() - 1) {
                    dialog->reject();
                    return;
                }
                dialog->accept();
            },
            "displayRelationsDialog");
        command->trigger();
        QVERIFY(s.idle());
        QCOMPARE(selectedRows.size(), qsizetype(2)); // Equal and Vertical of line three.
        QCOMPARE(allRows.size(), qsizetype(3));      // Parallel, Equal, Vertical.
        QVERIFY(sawStatus);
        // Entities are named as in the entity list ("Line 3").
        auto label = [&](const QString &id) {
            for (int i = 0; i < d.list->count(); ++i)
                if (d.id(i) == id)
                    return d.list->item(i)->text().section(" · ", 0, 0);
            return QString();
        };
        auto parallelRow = "Parallel | " + label(one) + ", " + label(two) + " | Satisfied";
        QVERIFY2(allRows.contains(parallelRow), qPrintable(allRows.join(" / ")));
        QCOMPARE(count(), all - 2);
        // Delete All in the dialog, then Cancel: nothing changes.
        auto cancel = test::whenModal(
            s.window.get(),
            [&](QDialog *dialog) {
                dialog->findChild<QComboBox *>("displayRelationsFilter")->setCurrentIndex(0);
                dialog->findChild<QPushButton *>("displayRelationsDeleteAll")->click();
                dialog->reject();
            },
            "displayRelationsDialog");
        command->trigger();
        QVERIFY(s.idle());
        QCOMPARE(count(), all - 2);
        QVERIFY(d.solve(false));
        auto done = d.finish();
        QVERIFY(done);
        QStringList kinds;
        for (auto &c : done->constraints)
            kinds << c.kind;
        kinds.sort();
        QCOMPARE(kinds, (QStringList{"Parallel", "Vertical"}));
        // Undo of the accepted sketch is the project's: the sketch edit is one revision.
        saveReopen(s, "relation-rows-management", measuredVolume(s),
                   1e-12); // No solid: the same answer.
        QCOMPARE(sketchOf(s, done->id).constraints.size(), size_t(2));
    }

    void popupToolbar() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        QVERIFY(d.show({-10, -10}, {90, 70}));
        auto rows1 = d.lines({{0, 0}, {30, 6}}), rows2 = d.lines({{0, 25}, {30, 33}});
        QVERIFY(rows1.size() == 1 && rows2.size() == 1);
        auto one = d.id(rows1[0]), two = d.id(rows2[0]);
        int p = d.guidePoint({50, 5}), q = d.guidePoint({70, 12});
        QVERIFY(p >= 0 && q >= 0);
        auto pId = d.id(p), qId = d.id(q);
        sketch::Vec2 empty{80, 60};
        auto *canvas = d.canvas;
        auto rest = [&] { return wait([&] { return d.panel->relationPopupVisible(); }, 3000); };

        // Two lines: the toolbar appears once the pointer rests, near it.
        QVERIFY(pickOnCanvas(d, {{15, 3}, {15, 29}}, {one, two}, empty));
        QVERIFY(rest());
        auto offered = popupKinds(d.panel);
        QVERIFY(offered.contains("Collinear") && offered.contains("Parallel") &&
                offered.contains("Horizontal") && offered.contains("Equal"));
        QVERIFY(!offered.contains("Tangent") && !offered.contains("Merge"));
        QVERIFY(sameAsList(d, offered));
        auto *popup = canvas->findChild<QFrame *>("sketchRelationPopup");
        auto clickedAt = canvas->screen({.015, .029}).toPoint();
        QVERIFY((popup->geometry().topLeft() - clickedAt).manhattanLength() < 60 ||
                popup->geometry().contains(clickedAt + QPoint(16, 16)) ||
                canvas->rect().contains(popup->geometry()));
        auto *collinear = popup->findChild<QToolButton *>("relationPopupCollinear");
        QCOMPARE(collinear->text(), QString("Make Collinear"));
        int before = widget<QListWidget>(s, "sketchConstraints")->count();
        QTest::mouseClick(collinear, Qt::LeftButton);
        QCOMPARE(widget<QListWidget>(s, "sketchConstraints")->count(), before + 1);
        QVERIFY(!d.panel->relationPopupVisible());

        // Two points: Make Horizontal, Make Vertical, Merge Points (T4 p31-32).
        QVERIFY(pickOnCanvas(d, {{50, 5}, {70, 12}}, {pId, qId}, empty));
        QVERIFY(rest());
        offered = popupKinds(d.panel);
        QVERIFY(offered.contains("Horizontal") && offered.contains("Vertical") &&
                offered.contains("Merge") && !offered.contains("Parallel"));
        QVERIFY(sameAsList(d, offered));
        QCOMPARE(popup->findChild<QToolButton *>("relationPopupMerge")->text(),
                 QString("Merge Points"));
        // The pointer moving away hides it; it stays hidden while the pointer moves on.
        auto anchor = canvas->screen({.070, .012}).toPoint();
        hoverAt(canvas, anchor + QPoint(30, 0));
        QVERIFY(d.panel->relationPopupVisible());
        hoverAt(canvas, anchor + QPoint(200, 120));
        QVERIFY(!d.panel->relationPopupVisible());
        QTest::qWait(700);
        QVERIFY(!d.panel->relationPopupVisible());

        // A new pick, the pointer kept moving: no toolbar until it rests.
        QVERIFY(pickOnCanvas(d, {{50, 5}, {70, 12}}, {pId, qId}, empty));
        for (int i = 0; i < 8; ++i) {
            hoverAt(canvas, anchor + QPoint(i * 3, i * 2));
            QTest::qWait(100);
            QVERIFY(!d.panel->relationPopupVisible());
        }
        QVERIFY(rest());
        QTest::mouseClick(popup->findChild<QToolButton *>("relationPopupHorizontal"),
                          Qt::LeftButton);
        QVERIFY(d.solve(false));
        auto done = d.finish();
        QVERIFY(done);
        checkNear(done->entity(pId).point.y, done->entity(qId).point.y, 1e-12);
        auto a = direction(*done, one), b = direction(*done, two);
        checkNear(cross(a, b), 0, 1e-9);
        checkNear(offLine(*done, done->entity(done->entity(two).a).point, one), 0, 1e-9);
        // No toolbar outside a sketch edit.
        QVERIFY(!d.panel->relationPopupVisible());
    }

    void perimeterCircle() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        QVERIFY(d.show({-10, -10}, {170, 90}));
        auto sides = d.lines({{0, 0}, {60, 0}, {0, 80}, {0, 0}});
        QCOMPARE(sides.size(), size_t(3));
        int guide = d.guidePoint({150, 40});
        QVERIFY(guide >= 0);
        auto guideId = d.id(guide);
        auto circles = [&](int from) { return d.rows(from, "Circle"); };

        // Where a click lands: on a whole pixel, then snapped, as the tool receives it.
        auto landed = [&](sketch::Vec2 at) {
            auto pixel = d.canvas->screen({at.x * 1e-3, at.y * 1e-3}).toPoint();
            return d.canvas->snapPoint(d.canvas->local(QPointF(pixel)));
        };
        // Three free clicks: the circle through them.
        int from = d.list->count();
        // The tool shares the Circle flyout in the Sketch tab, as in SOLIDWORKS.
        auto *perimeterTool = s.window->command("sketch.tool.Perimeter Circle");
        auto *flyout = s.window->findChild<QToolButton *>("sketchCircleFlyout");
        QVERIFY(flyout && flyout->menu() && flyout->menu()->actions().contains(perimeterTool));
        d.pick("Perimeter Circle");
        QCOMPARE(flyout->defaultAction(), perimeterTool);
        QVERIFY(d.click({100, 10}) && d.click({130, 40}));
        QVERIFY(circles(from).empty());
        QVERIFY(d.canvas->accessibleDescription().contains("point 3 of 3"));
        QVERIFY(d.click({100, 70}));
        auto free = circles(from);
        QCOMPARE(free.size(), size_t(1));
        auto freeId = d.id(free[0]);
        // A click on the guide point: the circle passes through it (Coincident).
        from = d.list->count();
        QVERIFY(d.click({150, 40}) && d.click({140, 60}) && d.click({140, 20}));
        auto through = circles(from);
        QCOMPARE(through.size(), size_t(1));
        auto throughId = d.id(through[0]);
        // Clicks on the triangle's three sides: the inscribed circle, tangent to each.
        from = d.list->count();
        QVERIFY(d.click({30, 0.3}) && d.click({30, 40}) && d.click({0.3, 50}));
        auto inscribed = circles(from);
        QCOMPARE(inscribed.size(), size_t(1));
        auto inscribedId = d.id(inscribed[0]);
        QVERIFY(d.solve(false));
        auto done = d.finish();
        QVERIFY(done);
        auto &sk = *done;
        auto &c = sk.entity(freeId);
        for (sketch::Vec2 at : {sketch::Vec2{100, 10}, {130, 40}, {100, 70}})
            checkNear(sketch::length(sk.entity(c.a).point, landed(at)), c.radius, 1e-9);
        checkNear(c.radius, .03, 3 / d.canvas->pixelsPerMetre());
        auto &t = sk.entity(throughId);
        checkNear(sketch::length(sk.entity(t.a).point, sk.entity(guideId).point), t.radius, 1e-9);
        QVERIFY(std::any_of(sk.constraints.begin(), sk.constraints.end(), [&](auto &k) {
            return k.kind == "Coincident" && k.a == guideId && k.b == throughId;
        }));
        auto &in = sk.entity(inscribedId);
        int tangents = 0;
        for (int row : sides) {
            auto side = d.id(row);
            tangents += std::any_of(sk.constraints.begin(), sk.constraints.end(), [&](auto &k) {
                return k.kind == "Tangent" && k.a == side && k.b == inscribedId;
            });
            checkNear(offLine(sk, sk.entity(in.a).point, side), in.radius, 1e-9);
        }
        QCOMPARE(tangents, 3);
        // The triangle as drawn (its corners on whole pixels): inradius = 2 area / perimeter.
        auto corner = [&](int row, bool end) {
            auto &line = sk.entity(d.id(row));
            return sk.entity(end ? line.b : line.a).point;
        };
        auto A = corner(sides[0], false), B = corner(sides[1], false), C = corner(sides[2], false);
        double area = std::abs((B.x - A.x) * (C.y - A.y) - (C.x - A.x) * (B.y - A.y)) / 2,
               perimeter = sketch::length(A, B) + sketch::length(B, C) + sketch::length(C, A);
        checkNear(in.radius, 2 * area / perimeter, 1e-9);
        checkNear(in.radius, .02, 3 / d.canvas->pixelsPerMetre());
        saveReopen(s, "relation-rows-perimeter", measuredVolume(s),
                   1e-12); // No solid: the same answer.
        QCOMPARE(sketchOf(s, sk.id).entities.size(), sk.entities.size());
    }
};

int main(int argc, char **argv) {
    return cm5_native::run<RelationRowsNative>(argc, argv);
}
#include "relation_rows_native.moc"
