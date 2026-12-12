// CM2-C: the T3 "Editing Part" course corpus, natively. Nothing is seeded: each tutorial is
// drawn with pointer clicks on the sketch canvas with Grid snap on (the course snaps to its
// grid), edited with the CM2 commands the course uses, selected on the canvas (a plain click
// on empty space clears, Ctrl/Cmd-click adds) and started from the Sketch tab or Tools >
// Sketch Tools. The result is checked exactly against the kernel-free oracle in CourseT3.hpp
// and then extruded 10 mm, a check the course does not make, so the kernel's region agrees
// with the oracle's area.
//  1. Tutorial 1 (pages 2-17): circles, lines, Trim to closest on lines, circles and arcs,
//     Circular Sketch Pattern of the lobe and of the radius 5 circle.
//  2. Tutorial 2 (pages 17-28): centerline, Dynamic Mirror, fillets of radius 10 with equal
//     radii, equal-distance chamfers of 10 with the constraint-loss confirmation.
//  3. Tutorial 3 (pages 28-34): Offset Entities with Select chain, Bi-directional, Cap ends
//     (Lines) and Base geometry made construction.
//  4. The Trim Entities methods the tutorials do not use (pages 10-13): Trim away inside,
//     Trim away outside, Trim to closest on a line, Dynamic extend and Extend to apparent
//     intersection.
//  5. Sketch Fillet of spline/spline and spline/arc corners (page 24).
//  6. The sketches are saved and reopened unchanged.
#include "CourseT3.hpp"
#include "NativeCM5.hpp"
#include "sketch/Curves.hpp"
#include <QGroupBox>
#include <QMenu>
#include <QMenuBar>
#include <QToolButton>

using namespace cad;
using namespace cm5_native;

namespace {
QPoint at(Drawing &d, sketch::Vec2 mm) {
    return d.canvas->screen({mm.x * 1e-3, mm.y * 1e-3}).toPoint();
}
bool select(Drawing &d, const std::vector<sketch::Vec2> &picks, sketch::Vec2 empty, int count) {
    d.pick("Select / drag");
    QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, empty));
    for (auto p : picks)
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::ControlModifier, at(d, p));
    if (int(d.list->selectedItems().size()) != count) {
        QStringList chosen;
        for (auto *item : d.list->selectedItems())
            chosen.append(item->text());
        qWarning() << "Canvas picks selected" << chosen << "expected" << count;
        return false;
    }
    return true;
}
// The one entity a Ctrl/Cmd-click at `on` selects, after a plain click on `empty`.
QString picked(Drawing &d, sketch::Vec2 on, sketch::Vec2 empty) {
    if (!select(d, {on}, empty, 1))
        return {};
    return d.list->selectedItems().front()->data(Qt::UserRole).toString();
}
bool launch(SessionCM5 &s, const QString &command) {
    auto *action = s.window->command(command);
    if (!action || !action->isEnabled()) {
        qWarning() << "Command unavailable:" << command;
        return false;
    }
    for (auto *button : s.window->findChildren<QToolButton *>()) {
        if (!button->isVisible())
            continue;
        if (button->defaultAction() == action) {
            QTest::mouseClick(button, Qt::LeftButton, Qt::NoModifier,
                              QPoint(6, button->height() / 2));
            return true;
        }
        if (button->menu() && button->menu()->actions().contains(action)) {
            action->trigger();
            return true;
        }
    }
    for (auto *menu : s.window->menuBar()->findChildren<QMenu *>())
        if (menu->title() == "Sketch &Tools" && menu->actions().contains(action)) {
            action->trigger();
            return true;
        }
    qWarning() << command << "is neither on the Sketch tab nor in Tools > Sketch Tools";
    return false;
}
bool begin(SessionCM5 &s, Drawing &d, sketch::Vec2 low, sketch::Vec2 high) {
    if (!d.begin())
        return false;
    auto *grid = s.window->command("sketch.grid");
    if (!grid->isChecked())
        grid->trigger();
    return grid->isChecked() && d.show(low, high);
}
void setNumber(SessionCM5 &s, const char *key, const QString &value) {
    widget<QLineEdit>(s, qPrintable(QString("sketchEdit_") + key))->setText(value);
}
void setCheck(SessionCM5 &s, const char *key, bool on) {
    widget<QCheckBox>(s, qPrintable(QString("sketchEdit_") + key))->setChecked(on);
}
QStringList rowsText(Drawing &d) {
    QStringList out;
    for (int i = 0; i < d.list->count(); ++i)
        out.append(d.list->item(i)->text());
    return out;
}
// Previews the operation, accepts a disclosure when there is one (reported through
// `disclosed`), applies it and undoes and redoes the draft edit. True when the draft changed.
bool previewApply(SessionCM5 &s, Drawing &d, const QString &mode, bool click = true,
                  int *disclosed = nullptr) {
    auto *group = widget<QGroupBox>(s, "lineEditProperties");
    auto *apply = widget<QPushButton>(s, "applyLineEdit");
    auto *disclosure = widget<QListWidget>(s, "lineEditDisclosure");
    auto *consent = widget<QCheckBox>(s, "lineEditConsent");
    if (!group->isVisible() || widget<QComboBox>(s, "lineEditMode")->currentText() != mode) {
        qWarning() << "PropertyManager not showing" << mode << group->isVisible()
                   << widget<QComboBox>(s, "lineEditMode")->currentText();
        return false;
    }
    auto before = rowsText(d);
    auto revision = s.client->state().revision;
    QSignalSpy delivered(s.client, &Client::sketchEditPreview);
    if (click) {
        auto *button = widget<QPushButton>(s, "previewLineEdit");
        if (!wait([&] { return button->height() > 0 && button->isEnabled(); })) {
            qWarning() << "Preview button not ready" << button->geometry();
            return false;
        }
        QTest::mouseClick(button, Qt::LeftButton);
    }
    if (!wait([&] { return !delivered.empty() && !s.client->outstanding(); })) {
        qWarning() << mode << "preview refused:" << s.client->state().message
                   << widget<QLabel>(s, "sketchContext")->text();
        return false;
    }
    if (rowsText(d) != before || s.client->state().revision != revision)
        return false;
    if (disclosed)
        *disclosed = disclosure->count();
    for (int i = 0; i < disclosure->count(); ++i)
        qInfo().noquote() << mode << "discloses" << disclosure->item(i)->text();
    if (disclosure->count() > 0) {
        if (apply->isEnabled() || !consent->isVisible()) {
            qWarning() << mode << "applies without the constraint decision";
            return false;
        }
        consent->setChecked(true);
    }
    if (!apply->isEnabled())
        return false;
    QTest::mouseClick(apply, Qt::LeftButton);
    auto after = rowsText(d);
    if (after == before) {
        qWarning() << mode << "applied nothing";
        return false;
    }
    s.window->command("undo")->trigger();
    if (rowsText(d) != before)
        return false;
    s.window->command("redo")->trigger();
    return rowsText(d) == after;
}
// Trim Entities: the curve picked on the canvas is the source, `boundaries` the curves chosen
// in the PropertyManager (none: every curve), and a click on the canvas at `remove` is the
// part to trim or the end to extend.
bool trim(SessionCM5 &s, Drawing &d, const QString &mode, sketch::Vec2 sourceOn,
          sketch::Vec2 remove, sketch::Vec2 empty, const QStringList &boundaries = {}) {
    auto source = picked(d, sourceOn, empty);
    if (source.isEmpty())
        return false;
    d.pick("Trim / extend");
    widget<QComboBox>(s, "lineEditMode")->setCurrentText(mode);
    auto *sources = widget<QComboBox>(s, "lineEditSource");
    int index = sources->findData(source);
    if (index < 0) {
        qWarning() << mode << "does not offer the picked curve as its source";
        return false;
    }
    sources->setCurrentIndex(index);
    auto *list = widget<QListWidget>(s, "lineEditBoundaries");
    for (int i = 0; i < list->count(); ++i)
        list->item(i)->setSelected(
            boundaries.contains(list->item(i)->data(Qt::UserRole).toString()));
    QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, remove));
    return previewApply(s, d, mode, false);
}
sketch::Vec2 mm(const sketch::Sketch &s, const QString &point) {
    auto p = s.entity(point).point;
    return {p.x * 1e3, p.y * 1e3};
}
int countKind(const sketch::Sketch &s, const QString &kind, bool construction = false) {
    return int(std::count_if(s.entities.begin(), s.entities.end(), [&](auto &e) {
        return e.kind == kind && e.construction == construction;
    }));
}
bool near(sketch::Vec2 a, sketch::Vec2 b, double tol) {
    return std::hypot(a.x - b.x, a.y - b.y) <= tol;
}
bool hasLine(const sketch::Sketch &s, sketch::Vec2 p, sketch::Vec2 q, double tol,
             bool construction = false, bool quiet = false) {
    for (auto &e : s.entities)
        if (e.kind == "Line" && e.construction == construction) {
            auto a = mm(s, e.a), b = mm(s, e.b);
            if ((near(a, p, tol) && near(b, q, tol)) || (near(a, q, tol) && near(b, p, tol)))
                return true;
        }
    if (!quiet)
        qWarning() << "No line" << p.x << p.y << "-" << q.x << q.y;
    return false;
}
bool hasArc(const sketch::Sketch &s, const course_t3::ArcOf &arc, double tol) {
    for (auto &e : s.entities)
        if (e.kind == "Arc" && !e.construction && near(mm(s, e.a), arc.centre, tol) &&
            std::abs(e.radius * 1e3 - arc.radius) <= tol &&
            std::abs(std::abs(e.sweep) - arc.sweep) * arc.radius <= tol)
            return true;
    qWarning() << "No arc about" << arc.centre.x << arc.centre.y << "radius" << arc.radius
               << "sweep" << arc.sweep;
    return false;
}
bool hasCircle(const sketch::Sketch &s, const course_t3::CircleOf &circle, double tol) {
    for (auto &e : s.entities)
        if (e.kind == "Circle" && !e.construction && near(mm(s, e.a), circle.centre, tol) &&
            std::abs(e.radius * 1e3 - circle.radius) <= tol)
            return true;
    qWarning() << "No circle at" << circle.centre.x << circle.centre.y << "radius" << circle.radius;
    return false;
}
// Every oracle curve is in the sketch, and the sketch has no other arcs or circles.
bool matches(const sketch::Sketch &s, const course_t3::Expected &t, double tol) {
    bool ok = true;
    for (auto &l : t.lines)
        ok = hasLine(s, l.a, l.b, tol) && ok;
    for (auto &l : t.construction)
        ok = hasLine(s, l.a, l.b, tol, true) && ok;
    for (auto &a : t.arcs)
        ok = hasArc(s, a, tol) && ok;
    for (auto &c : t.circles)
        ok = hasCircle(s, c, tol) && ok;
    if (countKind(s, "Arc") != int(t.arcs.size()) ||
        countKind(s, "Circle") != int(t.circles.size())) {
        qWarning() << "Arcs" << countKind(s, "Arc") << "of" << t.arcs.size() << "circles"
                   << countKind(s, "Circle") << "of" << t.circles.size();
        return false;
    }
    return ok;
}
// Extrudes the accepted sketch 10 mm Blind, measures the part's volume (m^3) and undoes the
// extrusion, so the tutorials, which overlap on the Front Plane, do not merge.
double extrude10(SessionCM5 &s, const QString &sketch) {
    auto *panel = s.window->findChild<FeaturePanel *>();
    panel->begin("Extrude");
    if (!s.idle())
        return -1;
    chooseProfile(s, sketch);
    widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
    auto features = intents(s).size();
    if (!previewAndAccept(s) || intents(s).size() != features + 1)
        return -1;
    double volume = measuredVolume(s);
    s.window->command("undo")->trigger();
    if (!s.idle() || intents(s).size() != features)
        return -1;
    return volume;
}
} // namespace

class CourseT3Native : public QObject {
    Q_OBJECT
    SessionCM5 s;
    std::vector<QString> finished;
    // Course points come from snapped clicks, exact in binary; trimmed ends come from the
    // kernel's curve intersections, which agree to well under a nanometre.
    const double tol = 1e-7;
    void artifact(const QString &name) {
        if (!qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR"))
            return;
        auto out = qEnvironmentVariable("CAD_ARTIFACT_DIR");
        QDir().mkpath(out);
        s.window->grab().save(out + "/" + name + ".png");
    }
    void logSketch(const sketch::Sketch &done) {
        for (auto &e : done.entities) {
            if (e.kind == "Line")
                qInfo().noquote() << (e.construction ? "construction line" : "line")
                                  << mm(done, e.a).x << mm(done, e.a).y << "->" << mm(done, e.b).x
                                  << mm(done, e.b).y;
            else if (e.kind == "Arc" || e.kind == "Circle")
                qInfo().noquote() << e.kind << "centre" << mm(done, e.a).x << mm(done, e.a).y
                                  << "radius" << e.radius * 1e3 << "sweep" << e.sweep;
        }
    }

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
        QVERIFY(s.start());
    }
    void cleanup() {
        auto *panel = s.window->findChild<SketchPanel *>();
        if (panel->active()) {
            panel->discard();
            s.idle();
        }
    }

    // T3 Tutorial 1, pages 2-17.
    void tutorial1() {
        auto t = course_t3::tutorial1();
        Drawing d(s);
        QVERIFY(begin(s, d, {-80, -80}, {80, 80}));
        const sketch::Vec2 empty{0, -12};
        // Steps 7-14: the circles of radius 40 and 10, snapped to the grid as the course does.
        QVERIFY(d.circle({0, 0}, {40, 0}) >= 0);
        QVERIFY(d.circle({60, 0}, {70, 0}) >= 0);
        // Steps 15-18: the lines from the small circle's quadrants toward the big circle. They
        // are drawn past it, to (30, +-10), because the big circle crosses y = +-10 off the
        // grid; Trim to closest then removes the part inside it (a step the course does not
        // need: its lines end on the circle).
        QCOMPARE(int(d.lines({{60, 10}, {30, 10}}).size()), 1);
        QCOMPARE(int(d.lines({{60, -10}, {30, -10}}).size()), 1);
        QVERIFY(trim(s, d, "Trim to closest", {50, 10}, {34, 10}, empty));
        QVERIFY(trim(s, d, "Trim to closest", {50, -10}, {34, -10}, empty));
        // Steps 20-21 (Figure 3-8): the big circle between the lines and the small circle's
        // inner half.
        QVERIFY(trim(s, d, "Trim to closest", {0, 40}, {40, 0}, empty));
        QVERIFY(trim(s, d, "Trim to closest", {70, 0}, {50, 0}, empty));
        artifact("cm2c-t3-tutorial1-trimmed");
        // Steps 23-26: Circular Sketch Pattern of both lines and the arc, six instances, equal
        // spacing, about the origin.
        QVERIFY(select(d, {{50, 10}, {50, -10}, {70, 0}}, empty, 3));
        QVERIFY(launch(s, "sketch.op.CircularPattern"));
        setNumber(s, "center_x", "0");
        setNumber(s, "center_y", "0");
        setNumber(s, "count", "6");
        setNumber(s, "sweep", "360");
        setCheck(s, "equal_spacing", true);
        QVERIFY(previewApply(s, d, "Circular pattern"));
        // Step 27: Trim to closest removes the big circle inside each other lobe. The arc
        // that holds the lobe's neck is picked 30 degrees past it.
        for (int k = 1; k < 6; ++k) {
            double neck = k * course_t3::pi / 3, past = neck + course_t3::pi / 6;
            QVERIFY2(trim(s, d, "Trim to closest", {40 * std::cos(past), 40 * std::sin(past)},
                          {40 * std::cos(neck), 40 * std::sin(neck)}, empty),
                     qPrintable(QString("lobe %1").arg(k)));
        }
        artifact("cm2c-t3-tutorial1-outer-loop");
        // Inner cavities, steps 1-8: a circle at the lobe arc's centre, radius 5 set in the
        // PropertyManager, patterned six times about the origin.
        int hole = d.circle({60, 0}, {65, 0});
        QVERIFY(hole >= 0);
        QVERIFY(d.relate("Radius", {hole}, "5 mm"));
        QVERIFY(select(d, {{55, 0}}, empty, 1));
        QVERIFY(launch(s, "sketch.op.CircularPattern"));
        setNumber(s, "center_x", "0");
        setNumber(s, "center_y", "0");
        setNumber(s, "count", "6");
        QVERIFY(previewApply(s, d, "Circular pattern"));
        // Steps 9-10: the circle of radius 25 at the origin.
        int bore = d.circle({0, 0}, {25, 0});
        QVERIFY(bore >= 0);
        QVERIFY(d.relate("Radius", {bore}, "25 mm"));
        artifact("cm2c-t3-tutorial1-final");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        logSketch(*done);
        QVERIFY(matches(*done, t, tol));
        QCOMPARE(countKind(*done, "Line"), 12);
        double volume = extrude10(s, done->id);
        checkNear(volume, t.area * 10 * 1e-9, t.area * 10 * 1e-9 * 1e-9);
    }

    // T3 Tutorial 2, pages 17-28.
    void tutorial2() {
        auto t = course_t3::tutorial2();
        Drawing d(s);
        QVERIFY(begin(s, d, {-90, -10}, {90, 120}));
        const sketch::Vec2 empty{-50, 70};
        // Steps 1-3: the vertical centerline from the origin.
        auto axis = d.lines({{0, 0}, {0, 110}}, true);
        QCOMPARE(int(axis.size()), 1);
        auto centerline = d.id(axis[0]);
        // Steps 4-9: the left half of the section from the origin.
        QCOMPARE(
            int(d.lines({{0, 0}, {-75, 0}, {-75, 30}, {-25, 30}, {-25, 100}, {0, 100}}).size()), 5);
        // Steps 10-12: the circle of radius 10 at (-55, 15), its radius set in the
        // PropertyManager.
        int hole = d.circle({-55, 15}, {-45, 15});
        QVERIFY(hole >= 0);
        QVERIFY(d.relate("Radius", {hole}, "10 mm"));
        // The course turns Dynamic Mirror on before drawing, so each entity is mirrored as it
        // is made. Here Dynamic Mirror runs once on the drawn half and the centerline.
        QVERIFY(select(
            d, {{-37.5, 0}, {-75, 15}, {-50, 30}, {-25, 65}, {-12.5, 100}, {-65, 15}, {0, 50}},
            empty, 7));
        QVERIFY(launch(s, "sketch.op.DynamicMirror"));
        auto *mirrorLine = widget<QComboBox>(s, "sketchEditMirrorLine");
        mirrorLine->setCurrentIndex(mirrorLine->findData(centerline));
        QVERIFY(previewApply(s, d, "Dynamic mirror"));
        artifact("cm2c-t3-tutorial2-mirrored");
        // Fillets, steps 1-5 (Figure 3-19): the four corners at y = 30, radius 10, with
        // Dimension each fillet cleared, so the radii are equal.
        QVERIFY(select(d, {{-75, 30}, {-25, 30}, {25, 30}, {75, 30}}, empty, 4));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        setNumber(s, "radius", "10");
        QVERIFY(previewApply(s, d, "Fillet"));
        artifact("cm2c-t3-tutorial2-filleted");
        // Chamfers, steps 1-5 (Figures 3-21 and 3-22): Distance-distance with Equal distance,
        // 10. The first set loses a sketch constraint, and the course asks first.
        int lost = 0;
        QVERIFY(select(d, {{-25, 70}, {-10, 100}}, empty, 2));
        QVERIFY(launch(s, "sketch.op.Chamfer"));
        widget<QComboBox>(s, "sketchEditMethod")->setCurrentText("Equal distance");
        setNumber(s, "distance", "10");
        QVERIFY(previewApply(s, d, "Chamfer", true, &lost));
        qInfo() << "First chamfer disclosed" << lost << "constraints";
        QVERIFY(lost > 0);
        QVERIFY(select(d, {{25, 70}, {10, 100}}, empty, 2));
        QVERIFY(launch(s, "sketch.op.Chamfer"));
        widget<QComboBox>(s, "sketchEditMethod")->setCurrentText("Equal distance");
        setNumber(s, "distance", "10");
        QVERIFY(previewApply(s, d, "Chamfer"));
        artifact("cm2c-t3-tutorial2-final");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        logSketch(*done);
        QVERIFY(matches(*done, t, tol));
        // Dimension each fillet cleared: the four fillets are held equal to one another.
        QStringList fillets;
        for (auto &e : done->entities)
            if (e.kind == "Arc" && std::abs(e.radius - .01) < 1e-12)
                fillets.append(e.id);
        QCOMPARE(fillets.size(), 4);
        int equal =
            int(std::count_if(done->constraints.begin(), done->constraints.end(), [&](auto &c) {
                return c.kind == "Equal" && fillets.contains(c.a) && fillets.contains(c.b);
            }));
        QCOMPARE(equal, 3);
        // The bottom and top: one line each in the course; here a line and its mirror,
        // which meet on the centerline, unless they were merged.
        for (auto &span : course_t3::tutorial2Spans()) {
            sketch::Vec2 mid{(span.a.x + span.b.x) / 2, span.a.y};
            bool whole = hasLine(*done, span.a, span.b, tol, false, true);
            qInfo() << "Span at y =" << span.a.y << (whole ? "is one line" : "is two lines");
            QVERIFY(whole ||
                    (hasLine(*done, span.a, mid, tol) && hasLine(*done, mid, span.b, tol)));
        }
        double volume = extrude10(s, done->id);
        checkNear(volume, t.area * 10 * 1e-9, t.area * 10 * 1e-9 * 1e-9);
    }

    // T3 Tutorial 3, pages 28-34.
    void tutorial3() {
        auto t = course_t3::tutorial3();
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -20}, {150, 40}));
        const sketch::Vec2 empty{70, 30};
        // Steps 1-9: the symmetric line, snapped to the grid.
        QCOMPARE(int(d.lines(course_t3::tutorial3Chain()).size()), 9);
        // Offsetting, steps 1-9: Offset Distance 2.5, Select chain (selected by default), one
        // entity picked, Bi-directional, Cap ends with Lines, Base geometry construction.
        QVERIFY(select(d, {{7.5, 0}}, empty, 1));
        QVERIFY(launch(s, "sketch.op.Offset"));
        QVERIFY(widget<QCheckBox>(s, "sketchEdit_select_chain")->isChecked());
        setNumber(s, "distance", "2.5");
        setCheck(s, "reverse", false);
        setCheck(s, "bidirectional", true);
        QVERIFY(widget<QComboBox>(s, "sketchEditCaps")->isVisible());
        widget<QComboBox>(s, "sketchEditCaps")->setCurrentText("Line");
        setCheck(s, "make_construction", true);
        QVERIFY(previewApply(s, d, "Offset entities"));
        artifact("cm2c-t3-tutorial3-final");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        logSketch(*done);
        QVERIFY(matches(*done, t, tol));
        QCOMPARE(countKind(*done, "Line"), 20);
        QCOMPARE(countKind(*done, "Line", true), 9);
        double volume = extrude10(s, done->id);
        checkNear(volume, t.area * 10 * 1e-9, t.area * 10 * 1e-9 * 1e-9);
    }

    // The Trim Entities methods of pages 10-13 that the tutorials do not use.
    void trimMethods() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -15}, {50, 145}));
        const sketch::Vec2 empty{45, 140};
        auto id = [&](const std::vector<int> &rows) { return d.id(rows.at(0)); };
        // Trim away inside: the line's part between the two boundaries goes.
        QCOMPARE(int(d.lines({{0, 0}, {40, 0}}).size()), 1);
        auto in1 = id(d.lines({{10, -10}, {10, 10}})), in2 = id(d.lines({{30, -10}, {30, 10}}));
        QVERIFY(trim(s, d, "Trim away inside", {20, 0}, {20, 0}, empty, {in1, in2}));
        // Trim away outside: the parts beyond them go.
        QCOMPARE(int(d.lines({{0, 30}, {40, 30}}).size()), 1);
        auto out1 = id(d.lines({{10, 20}, {10, 40}})), out2 = id(d.lines({{30, 20}, {30, 40}}));
        QVERIFY(trim(s, d, "Trim away outside", {20, 30}, {20, 30}, empty, {out1, out2}));
        // Trim to closest on a line: the clicked part to its closest intersection goes.
        QCOMPARE(int(d.lines({{0, 60}, {40, 60}}).size()), 1);
        QCOMPARE(int(d.lines({{20, 50}, {20, 70}}).size()), 1);
        QVERIFY(trim(s, d, "Trim to closest", {30, 60}, {30, 60}, empty));
        // Dynamic extend: the clicked end runs to the next boundary.
        QCOMPARE(int(d.lines({{0, 90}, {20, 90}}).size()), 1);
        auto wall = id(d.lines({{35, 80}, {35, 100}}));
        QVERIFY(trim(s, d, "Dynamic extend", {10, 90}, {17, 90}, empty, {wall}));
        // Extend to apparent intersection: the boundary does not reach the line's path.
        QCOMPARE(int(d.lines({{0, 120}, {20, 120}}).size()), 1);
        auto stub = id(d.lines({{35, 125}, {35, 140}}));
        QVERIFY(trim(s, d, "Extend to apparent intersection", {10, 120}, {17, 120}, empty, {stub}));
        artifact("cm2c-trim-methods");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        const double exact = 1e-9;
        QVERIFY(hasLine(*done, {0, 0}, {10, 0}, exact));
        QVERIFY(hasLine(*done, {30, 0}, {40, 0}, exact));
        QVERIFY(hasLine(*done, {10, 30}, {30, 30}, exact));
        QVERIFY(hasLine(*done, {0, 60}, {20, 60}, exact));
        QVERIFY(hasLine(*done, {0, 90}, {35, 90}, exact));
        QVERIFY(hasLine(*done, {0, 120}, {35, 120}, exact));
        QCOMPARE(countKind(*done, "Line"), 13);
    }

    // Sketch Fillet of a spline/spline and a spline/arc corner (page 24: two splines, a spline
    // and an arc).
    void splineFillets() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -10}, {100, 30}));
        const sketch::Vec2 empty{45, 25};
        auto spline = [&](std::initializer_list<sketch::Vec2> through) {
            int from = d.list->count();
            d.pick("Spline");
            for (auto p : through)
                if (!d.click(p))
                    return false;
            widget<QPushButton>(s, "completeSketchSpline")->click();
            return s.idle() && d.rows(from, "Spline").size() == 1;
        };
        // Two splines meeting in a V at (20, 0).
        QVERIFY(spline({{0, 10}, {6, 12}, {14, 8}, {20, 0}}));
        QVERIFY(spline({{20, 0}, {26, 8}, {34, 12}, {40, 10}}));
        // The corner point the two splines share.
        QVERIFY(select(d, {{20, 0}}, empty, 1));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        setNumber(s, "radius", "2");
        setCheck(s, "keep_corner", false);
        QVERIFY(previewApply(s, d, "Fillet"));
        // A spline and a 3 point arc that meet at (80, 0).
        QVERIFY(spline({{60, 10}, {66, 12}, {74, 8}, {80, 0}}));
        QVERIFY(d.arc({80, 0}, {90, 10}, {83, 7}) >= 0);
        QVERIFY(select(d, {{80, 0}}, empty, 1));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        setNumber(s, "radius", "2");
        setCheck(s, "keep_corner", false);
        QVERIFY(previewApply(s, d, "Fillet"));
        artifact("cm2c-spline-fillets");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        logSketch(*done);
        // Two fillet arcs of radius 2, each tangent to both curves: each end is an end of a
        // neighbour, and there the neighbour's direction is perpendicular to the radius.
        QStringList fillets;
        for (auto &e : done->entities)
            if (e.kind == "Arc" && std::abs(e.radius - .002) < 1e-12)
                fillets.append(e.id);
        QCOMPARE(fillets.size(), 2);
        int fillet = 0;
        for (auto value : done->edits)
            fillet += value.toMap().value("mode") == "Fillet";
        QCOMPARE(fillet, 2);
        for (auto &arcId : fillets) {
            auto &arc = done->entity(arcId);
            auto centre = done->entity(arc.a).point;
            for (double t : {arc.start, arc.start + arc.sweep}) {
                sketch::Vec2 end{centre.x + arc.radius * std::cos(t),
                                 centre.y + arc.radius * std::sin(t)};
                bool tangent = false;
                for (auto &e : done->entities) {
                    if (e.id == arcId || (e.kind != "Spline" && e.kind != "Arc"))
                        continue;
                    auto [u0, u1] = sketch::curveRange(e);
                    for (double u : {u0, u1}) {
                        auto p = sketch::curveValue(*done, e, u);
                        if (sketch::length(p, end) > 1e-10)
                            continue;
                        double h = (u1 - u0) * 1e-7;
                        auto q = sketch::curveValue(*done, e, u == u0 ? u + h : u - h);
                        sketch::Vec2 along{q.x - p.x, q.y - p.y},
                            radial{p.x - centre.x, p.y - centre.y};
                        double cosine = (along.x * radial.x + along.y * radial.y) /
                                        (std::hypot(along.x, along.y) * arc.radius);
                        tangent = tangent || std::abs(cosine) < 1e-5;
                    }
                }
                QVERIFY2(tangent, qPrintable("Fillet end not tangent to a neighbour: " + arcId));
            }
        }
    }

    // Cases of the register rows that the other native tests do not reach: Corner on crossing
    // lines (CM-042), Offset Entities on a circle (CM-058) and Dynamic extend with nothing in
    // reach (CM-046), which is refused with a message.
    void otherCases() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -55}, {80, 25}));
        const sketch::Vec2 empty{70, 15};
        // Corner: the crossing lines keep the part of each clicked.
        QCOMPARE(int(d.lines({{0, 0}, {40, 0}}).size()), 1);
        auto vertical = d.id(d.lines({{20, -10}, {20, 20}}).at(0));
        auto horizontal = picked(d, {8, 0}, empty);
        QVERIFY(!horizontal.isEmpty());
        d.pick("Trim / extend");
        widget<QComboBox>(s, "lineEditMode")->setCurrentText("Corner");
        auto *sources = widget<QComboBox>(s, "lineEditSource");
        sources->setCurrentIndex(sources->findData(horizontal));
        auto *list = widget<QListWidget>(s, "lineEditBoundaries");
        for (int i = 0; i < list->count(); ++i)
            list->item(i)->setSelected(list->item(i)->data(Qt::UserRole) == vertical);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {8, 0}));
        QVERIFY(widget<QLabel>(s, "sketchContext")->text().contains("second curve"));
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {20, 14}));
        QVERIFY(previewApply(s, d, "Corner", false));
        // Offset Entities on a circle, 3 mm outward.
        QVERIFY(d.circle({60, -30}, {65, -30}) >= 0);
        QVERIFY(select(d, {{60, -25}}, empty, 1));
        QVERIFY(launch(s, "sketch.op.Offset"));
        setNumber(s, "distance", "3");
        setCheck(s, "reverse", false);
        setCheck(s, "bidirectional", false);
        setCheck(s, "make_construction", false);
        QVERIFY(previewApply(s, d, "Offset entities"));
        // Dynamic extend with no curve beyond the clicked end, on its line or its path:
        // refused with a reason,
        // nothing to apply and the draft unchanged.
        QCOMPARE(int(d.lines({{0, -48}, {20, -48}}).size()), 1);
        QCOMPARE(int(d.lines({{-5, -52}, {-5, -44}}).size()), 1);
        auto line = picked(d, {10, -48}, empty);
        QVERIFY(!line.isEmpty());
        d.pick("Trim / extend");
        widget<QComboBox>(s, "lineEditMode")->setCurrentText("Dynamic extend");
        sources->setCurrentIndex(sources->findData(line));
        list->clearSelection();
        auto before = rowsText(d);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {17, -48}));
        auto *context = widget<QLabel>(s, "sketchContext");
        bool refused = wait(
            [&] {
                return !s.client->outstanding() &&
                       (s.client->state().message.startsWith("ReferenceMissing") ||
                        context->text().contains("ReferenceMissing"));
            },
            5000);
        qInfo().noquote() << "Dynamic extend out of reach:" << s.client->state().message << "/"
                          << context->text();
        QVERIFY(refused);
        QVERIFY(!widget<QPushButton>(s, "applyLineEdit")->isEnabled());
        QCOMPARE(rowsText(d), before);
        artifact("cm2c-other-cases");
        // The refused request is dismissed before Finish Sketch.
        auto *cancel = widget<QPushButton>(s, "cancelLineEdit");
        if (cancel->isVisible())
            QTest::mouseClick(cancel, Qt::LeftButton);
        d.pick("Select / drag");
        QVERIFY(s.idle());
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        const double exact = 1e-9;
        QVERIFY(hasLine(*done, {0, 0}, {20, 0}, exact));
        QVERIFY(hasLine(*done, {20, 0}, {20, 20}, exact));
        QVERIFY(hasCircle(*done, {{60, -30}, 8}, exact) || hasCircle(*done, {{60, -30}, 2}, exact));
        QVERIFY(hasCircle(*done, {{60, -30}, 5}, exact));
        QVERIFY(hasLine(*done, {0, -48}, {20, -48}, exact));
    }

    void saveReopen() {
        auto saved = sketch::parse(s.document().value("sketches").toArray());
        QCOMPARE(int(saved.size()), int(finished.size()));
        auto path = s.files.filePath("cm2c-course-t3.cadproj");
        s.client->saveProject(path, true);
        QTest::qWait(20);
        QVERIFY(wait([&] { return !s.client->outstanding(); }, 60000));
        s.client->closeProject();
        QVERIFY(s.idle());
        s.client->openProject(path);
        QVERIFY(
            wait([&] { return s.client->state().projectOpen && !s.client->outstanding(); }, 60000));
        QCOMPARE(sketch::encode(sketch::parse(s.document().value("sketches").toArray())),
                 sketch::encode(saved));
    }
};

int main(int argc, char **argv) {
    return run<CourseT3Native>(argc, argv);
}

#include "course_t3_native.moc"
