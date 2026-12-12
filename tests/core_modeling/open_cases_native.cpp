// CM2-D: the two app bugs CM2-C recorded, natively, and the CM2 acceptance cases CM2-C left
// open. Nothing is seeded: geometry is drawn with canvas clicks with Grid snap on, picked on
// the canvas and edited through the Sketch PropertyManager.
//  1. A refused Dynamic extend with the Trim tool still active does not block Finish Sketch.
//  2. A Radius dimension's label shows its value as soon as it is added, before any solve.
#include "NativeCM5.hpp"
#include "sketch/Curves.hpp"
#include <QGroupBox>
#include <QSignalSpy>
#include <numbers>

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
QString picked(Drawing &d, sketch::Vec2 on, sketch::Vec2 empty) {
    if (!select(d, {on}, empty, 1))
        return {};
    return d.list->selectedItems().front()->data(Qt::UserRole).toString();
}
bool begin(SessionCM5 &s, Drawing &d, sketch::Vec2 low, sketch::Vec2 high) {
    if (!d.begin())
        return false;
    auto *grid = s.window->command("sketch.grid");
    if (!grid->isChecked())
        grid->trigger();
    return grid->isChecked() && d.show(low, high);
}
QStringList rowsText(Drawing &d) {
    QStringList out;
    for (int i = 0; i < d.list->count(); ++i)
        out.append(d.list->item(i)->text());
    return out;
}
sketch::Vec2 mm(const sketch::Sketch &s, const QString &point) {
    auto p = s.entity(point).point;
    return {p.x * 1e3, p.y * 1e3};
}
bool near(sketch::Vec2 a, sketch::Vec2 b, double tol) {
    return std::hypot(a.x - b.x, a.y - b.y) <= tol;
}
bool hasLine(const sketch::Sketch &s, sketch::Vec2 p, sketch::Vec2 q, double tol) {
    for (auto &e : s.entities)
        if (e.kind == "Line" && !e.construction) {
            auto a = mm(s, e.a), b = mm(s, e.b);
            if ((near(a, p, tol) && near(b, q, tol)) || (near(a, q, tol) && near(b, p, tol)))
                return true;
        }
    qWarning() << "No line" << p.x << p.y << "-" << q.x << q.y;
    return false;
}
bool launch(SessionCM5 &s, const QString &command) {
    auto *action = s.window->command(command);
    if (!action || !action->isEnabled()) {
        qWarning() << "Command unavailable:" << command;
        return false;
    }
    action->trigger();
    return true;
}
void setNumber(SessionCM5 &s, const char *key, const QString &value) {
    widget<QLineEdit>(s, qPrintable(QString("sketchEdit_") + key))->setText(value);
}
// Waits for the worker's preview of the edit, accepts a constraint decision when one is
// listed, applies it, and undoes and redoes the draft edit. True when the draft changed.
bool applyPreview(SessionCM5 &s, Drawing &d, const QString &mode, QSignalSpy &delivered,
                  int *disclosed = nullptr) {
    auto *apply = widget<QPushButton>(s, "applyLineEdit");
    auto *disclosure = widget<QListWidget>(s, "lineEditDisclosure");
    auto before = rowsText(d);
    if (!wait([&] { return !delivered.empty() && !s.client->outstanding(); })) {
        qWarning() << mode << "preview refused:" << s.client->state().message
                   << widget<QLabel>(s, "sketchContext")->text();
        return false;
    }
    if (disclosed)
        *disclosed = disclosure->count();
    for (int i = 0; i < disclosure->count(); ++i)
        qInfo().noquote() << mode << "discloses" << disclosure->item(i)->text();
    if (disclosure->count() > 0)
        widget<QCheckBox>(s, "lineEditConsent")->setChecked(true);
    if (!apply->isEnabled())
        return false;
    QTest::mouseClick(apply, Qt::LeftButton);
    auto after = rowsText(d);
    auto *context = widget<QLabel>(s, "sketchContext");
    if (!context->text().contains("applied to draft")) {
        qWarning() << mode << "applied nothing:" << context->text();
        return false;
    }
    // An edit in place (a moved end) keeps the entity rows; undo and redo are checked by
    // the rows when they change.
    s.window->command("undo")->trigger();
    if (after != before && rowsText(d) != before)
        return false;
    s.window->command("redo")->trigger();
    return rowsText(d) == after;
}
bool previewApply(SessionCM5 &s, Drawing &d, const QString &mode, int *disclosed = nullptr) {
    QSignalSpy delivered(s.client, &Client::sketchEditPreview);
    auto *button = widget<QPushButton>(s, "previewLineEdit");
    if (!wait([&] { return button->height() > 0 && button->isEnabled(); }))
        return false;
    QTest::mouseClick(button, Qt::LeftButton);
    return applyPreview(s, d, mode, delivered, disclosed);
}
// Trim / extend with `mode`; the curve picked on the canvas at `sourceOn` is the source and
// `boundaries` are chosen in the PropertyManager list.
bool trimMode(SessionCM5 &s, Drawing &d, const QString &mode, sketch::Vec2 sourceOn,
              sketch::Vec2 empty, const QStringList &boundaries = {}) {
    auto source = picked(d, sourceOn, empty);
    if (source.isEmpty())
        return false;
    d.pick("Trim / extend");
    widget<QComboBox>(s, "lineEditMode")->setCurrentText(mode);
    auto *sources = widget<QComboBox>(s, "lineEditSource");
    int index = sources->findData(source);
    if (index < 0) {
        qWarning() << mode << "does not offer the picked curve" << source << "as its source";
        return false;
    }
    sources->setCurrentIndex(index);
    auto *list = widget<QListWidget>(s, "lineEditBoundaries");
    for (int i = 0; i < list->count(); ++i)
        list->item(i)->setSelected(
            boundaries.contains(list->item(i)->data(Qt::UserRole).toString()));
    return true;
}
// A press at the first point, pointer moves through the others with the left button held,
// and a release at the last, sent to the canvas directly (millimetres).
void dragAcross(Drawing &d, const std::vector<sketch::Vec2> &points) {
    auto send = [&](QEvent::Type type, sketch::Vec2 mm, Qt::MouseButton button,
                    Qt::MouseButtons held) {
        QPointF at = d.canvas->screen({mm.x * 1e-3, mm.y * 1e-3});
        QMouseEvent event(type, at, d.canvas->mapToGlobal(at), button, held, Qt::NoModifier);
        QApplication::sendEvent(d.canvas, &event);
    };
    send(QEvent::MouseButtonPress, points.front(), Qt::LeftButton, Qt::LeftButton);
    for (std::size_t i = 0; i + 1 < points.size(); ++i)
        for (int step = 1; step <= 8; ++step) {
            auto a = points[i], b = points[i + 1];
            send(QEvent::MouseMove, {a.x + (b.x - a.x) * step / 8, a.y + (b.y - a.y) * step / 8},
                 Qt::NoButton, Qt::LeftButton);
        }
    send(QEvent::MouseButtonRelease, points.back(), Qt::LeftButton, Qt::NoButton);
}
QString lineId(const sketch::Sketch &s, sketch::Vec2 p, sketch::Vec2 q) {
    for (auto &e : s.entities)
        if (e.kind == "Line") {
            auto a = mm(s, e.a), b = mm(s, e.b);
            if ((near(a, p, 1e-9) && near(b, q, 1e-9)) || (near(a, q, 1e-9) && near(b, p, 1e-9)))
                return e.id;
        }
    return {};
}
int countKind(const sketch::Sketch &s, const QString &kind, bool construction = false) {
    return int(std::count_if(s.entities.begin(), s.entities.end(), [&](auto &e) {
        return e.kind == kind && e.construction == construction;
    }));
}
} // namespace

class OpenCasesNative : public QObject {
    Q_OBJECT
    SessionCM5 s;
    const double exact = 1e-9;
    void artifact(const QString &name) {
        if (!qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR"))
            return;
        auto out = qEnvironmentVariable("CAD_ARTIFACT_DIR");
        QDir().mkpath(out);
        s.window->grab().save(out + "/" + name + ".png");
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

    // Bug 1: Dynamic extend with nothing beyond the clicked end is refused by the worker.
    // With the Trim tool still active and nothing dismissed, Finish Sketch finishes.
    void refusedExtendThenFinish() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -10}, {40, 20}));
        const sketch::Vec2 empty{35, 15};
        QCOMPARE(int(d.lines({{0, 0}, {20, 0}}).size()), 1);
        QCOMPARE(int(d.lines({{-5, -4}, {-5, 4}}).size()), 1);
        auto line = picked(d, {10, 0}, empty);
        QVERIFY(!line.isEmpty());
        d.pick("Trim / extend");
        widget<QComboBox>(s, "lineEditMode")->setCurrentText("Dynamic extend");
        auto *sources = widget<QComboBox>(s, "lineEditSource");
        sources->setCurrentIndex(sources->findData(line));
        widget<QListWidget>(s, "lineEditBoundaries")->clearSelection();
        auto before = rowsText(d);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {17, 0}));
        auto *context = widget<QLabel>(s, "sketchContext");
        QVERIFY(wait(
            [&] {
                return !s.client->outstanding() &&
                       (s.client->state().message.startsWith("ReferenceMissing") ||
                        context->text().contains("ReferenceMissing"));
            },
            5000));
        QVERIFY(!widget<QPushButton>(s, "applyLineEdit")->isEnabled());
        QCOMPARE(rowsText(d), before);
        QVERIFY(s.window->command("sketch.tool.Trim / extend")->isChecked());
        auto done = d.finish();
        QVERIFY2(done, qPrintable(context->text()));
        QVERIFY(hasLine(*done, {0, 0}, {20, 0}, exact));
        QVERIFY(hasLine(*done, {-5, -4}, {-5, 4}, exact));
    }

    // Bug 2: a Radius relation of 25 mm added in the PropertyManager is labelled 25 mm at
    // once, before the worker has solved the draft.
    void radiusLabelBeforeSolve() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-30, -30}, {30, 30}));
        int bore = d.circle({0, 0}, {20, 0});
        QVERIFY(bore >= 0);
        QVERIFY(d.relate("Radius", {bore}, "25 mm"));
        d.canvas->grab(); // paints the canvas now, without processing events
        auto labels = d.canvas->dimensionLabels();
        artifact("cm2d-radius-label");
        QVERIFY2(labels.contains("Radius 25 mm"), qPrintable(labels.join(" | ")));
        auto done = d.finish();
        QVERIFY(done);
        bool radius = false;
        for (auto &e : done->entities)
            radius = radius || (e.kind == "Circle" && std::abs(e.radius - 0.025) <= 1e-12);
        QVERIFY(radius);
    }

    // CM-041: Power trim mode itself on a circle: the clicked part between the two crossings
    // with a line goes; the rest stays one arc.
    void powerTrimCircle() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-25, -25}, {25, 25}));
        const sketch::Vec2 empty{20, 20};
        QVERIFY(d.circle({0, 0}, {10, 0}) >= 0);
        QCOMPARE(int(d.lines({{-15, 0}, {15, 0}}).size()), 1);
        // Start from a line-only method, whatever an earlier case left: its sources exclude
        // the circle, and switching to Power trim must list the circle again.
        auto circle = picked(d, {0, 10}, empty);
        QVERIFY(!circle.isEmpty());
        d.pick("Trim / extend");
        widget<QComboBox>(s, "lineEditMode")->setCurrentText("Dynamic extend");
        QCOMPARE(widget<QComboBox>(s, "lineEditSource")->findData(circle), -1);
        QVERIFY(trimMode(s, d, "Power trim", {0, 10}, empty));
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {0, 10}));
        QVERIFY(applyPreview(s, d, "Power trim", delivered));
        artifact("cm2d-power-trim-circle");
        auto done = d.finish();
        QVERIFY(done);
        QCOMPARE(countKind(*done, "Circle"), 0);
        QCOMPARE(countKind(*done, "Arc"), 1);
        for (auto &e : done->entities)
            if (e.kind == "Arc") {
                QVERIFY(std::abs(e.radius - .01) <= 1e-15);
                // The lower half is kept: from 180 to 360 degrees.
                QVERIFY(std::abs(e.sweep - std::numbers::pi) <= 1e-9);
                QVERIFY(std::abs(std::remainder(e.start - std::numbers::pi,
                                                2 * std::numbers::pi)) <= 1e-9);
            }
    }

    // CM-041: Power trim by dragging a gray trace across three lines; each is trimmed where
    // the trace crosses it.
    void powerTrimTrace() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-5, -15}, {45, 15}));
        const sketch::Vec2 empty{40, 12};
        QCOMPARE(int(d.lines({{0, 0}, {40, 0}}).size()), 1);
        QCOMPARE(int(d.lines({{10, -10}, {10, 10}}).size()), 1);
        QCOMPARE(int(d.lines({{30, -10}, {30, 10}}).size()), 1);
        d.pick("Trim / extend");
        widget<QComboBox>(s, "lineEditMode")->setCurrentText("Power trim");
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        dragAcross(d, {{5, 2}, {20, 0}, {35, -2}});
        QVERIFY(applyPreview(s, d, "Power trim", delivered));
        artifact("cm2d-power-trim-trace");
        auto done = d.finish();
        QVERIFY(done);
        QCOMPARE(countKind(*done, "Line"), 4);
        QVERIFY(hasLine(*done, {10, -10}, {10, 0}, exact));
        QVERIFY(hasLine(*done, {0, 0}, {10, 0}, exact));
        QVERIFY(hasLine(*done, {30, 0}, {40, 0}, exact));
        QVERIFY(hasLine(*done, {30, 0}, {30, 10}, exact));
    }

    // CM-041: Power trim, click and move: a click on a line's end, a move and a click
    // extends it along itself; again shortens it.
    void powerTrimMove() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-5, -10}, {45, 10}));
        QCOMPARE(int(d.lines({{0, 0}, {20, 0}}).size()), 1);
        d.pick("Trim / extend");
        widget<QComboBox>(s, "lineEditMode")->setCurrentText("Power trim");
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {20, 0}));
        QVERIFY(widget<QLabel>(s, "sketchContext")->text().contains("extend or shorten"));
        d.hover({30, 3});
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {35, 5}));
        QVERIFY(applyPreview(s, d, "Power trim", delivered));
        artifact("cm2d-power-trim-move");
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {0, 0}));
        QSignalSpy shorter(s.client, &Client::sketchEditPreview);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {5, -5}));
        QVERIFY(applyPreview(s, d, "Power trim", shorter));
        auto done = d.finish();
        QVERIFY(done);
        QCOMPARE(countKind(*done, "Line"), 1);
        QVERIFY(hasLine(*done, {5, 0}, {35, 0}, exact));
    }

    // CM-045: Trim to closest, a line dragged to another curve extends to it.
    void dragToExtend() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-5, -15}, {45, 15}));
        QCOMPARE(int(d.lines({{0, 0}, {20, 0}}).size()), 1);
        QCOMPARE(int(d.lines({{30, -10}, {30, 10}}).size()), 1);
        d.pick("Trim / extend");
        widget<QComboBox>(s, "lineEditMode")->setCurrentText("Trim to closest");
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        dragAcross(d, {{10, 0}, {25, 3}, {30, 5}});
        QVERIFY(applyPreview(s, d, "Trim to closest", delivered));
        artifact("cm2d-trim-to-closest-drag");
        auto done = d.finish();
        QVERIFY(done);
        QVERIFY(hasLine(*done, {0, 0}, {30, 0}, exact));
        QVERIFY(hasLine(*done, {30, -10}, {30, 10}, exact));
        QCOMPARE(done->edits.last().toMap().value("mode").toString(), QString("Trim to closest"));
    }

    // CM-046: Dynamic extend with a chosen boundary the line cannot reach extends to the
    // apparent intersection.
    void extendApparent() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-5, -5}, {40, 20}));
        const sketch::Vec2 empty{5, 15};
        QCOMPARE(int(d.lines({{0, 0}, {20, 0}}).size()), 1);
        QCOMPARE(int(d.lines({{30, 5}, {30, 15}}).size()), 1);
        auto boundary = picked(d, {30, 10}, empty);
        QVERIFY(!boundary.isEmpty());
        QVERIFY(trimMode(s, d, "Dynamic extend", {10, 0}, empty, {boundary}));
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {17, 0}));
        QVERIFY(applyPreview(s, d, "Dynamic extend", delivered));
        artifact("cm2d-dynamic-extend-apparent");
        auto done = d.finish();
        QVERIFY(done);
        QVERIFY(hasLine(*done, {0, 0}, {30, 0}, exact));
    }

    // CM-042: Corner on a line and an arc (the line extended to the arc), and on two arcs.
    void cornerArcs() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-25, -15}, {55, 25}));
        const sketch::Vec2 empty{-20, 20};
        QCOMPARE(int(d.lines({{-20, -10}, {0, -10}}).size()), 1);
        QVERIFY(d.arc({10, -10}, {50, -10}, {30, 10}) >= 0);
        auto line = picked(d, {-10, -10}, empty);
        auto arc = picked(d, {30, 10}, empty);
        QVERIFY(!line.isEmpty() && !arc.isEmpty());
        QVERIFY(trimMode(s, d, "Corner", {-10, -10}, empty, {arc}));
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {-10, -10}));
        QVERIFY(widget<QLabel>(s, "sketchContext")->text().contains("second curve"));
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {30, 10}));
        QVERIFY(applyPreview(s, d, "Corner", delivered));
        artifact("cm2d-corner-line-arc");
        auto done = d.finish();
        QVERIFY(done);
        // The line reaches the arc's end at (10, -10), and the arc keeps its radius.
        QVERIFY(hasLine(*done, {-20, -10}, {10, -10}, 1e-7));
        bool arcKept = false;
        for (auto &e : done->entities)
            arcKept = arcKept || (e.kind == "Arc" && std::abs(e.radius - .02) <= 1e-12);
        QVERIFY(arcKept);
        QCOMPARE(done->edits.last().toMap().value("mode").toString(), QString("Corner"));

        Drawing two(s);
        QVERIFY(begin(s, two, {-25, -5}, {55, 25}));
        QVERIFY(two.arc({-20, 0}, {20, 0}, {0, 20}) >= 0);
        QVERIFY(two.arc({10, 0}, {50, 0}, {30, 20}) >= 0);
        auto second = picked(two, {30, 20}, {-20, 20});
        QVERIFY(!second.isEmpty());
        QVERIFY(trimMode(s, two, "Corner", {0, 20}, {-20, 20}, {second}));
        QTest::mouseClick(two.canvas, Qt::LeftButton, Qt::NoModifier, at(two, {0, 20}));
        QSignalSpy arcs(s.client, &Client::sketchEditPreview);
        QTest::mouseClick(two.canvas, Qt::LeftButton, Qt::NoModifier, at(two, {30, 20}));
        QVERIFY(applyPreview(s, two, "Corner", arcs));
        artifact("cm2d-corner-two-arcs");
        auto arcsDone = two.finish();
        QVERIFY(arcsDone);
        // The two arcs now end at their crossing (15, sqrt(175)).
        std::vector<sketch::Vec2> ends;
        for (auto &e : arcsDone->entities)
            if (e.kind == "Arc")
                for (int end = 0; end < 2; ++end) {
                    auto p = sketch::curveEnd(*arcsDone, e, end);
                    ends.push_back({p.x * 1e3, p.y * 1e3});
                }
        QCOMPARE(int(ends.size()), 4);
        int atCrossing = int(std::count_if(
            ends.begin(), ends.end(), [](auto p) { return near(p, {15, std::sqrt(175.)}, 1e-7); }));
        QCOMPARE(atCrossing, 2);
    }

    // CM-054: an Equal distance chamfer of two lines that do not meet, measured from their
    // apparent corner.
    void chamferApart() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-35, -5}, {5, 35}));
        const sketch::Vec2 empty{-25, 25};
        QCOMPARE(int(d.lines({{-30, 0}, {-5, 0}}).size()), 1);
        QCOMPARE(int(d.lines({{0, 5}, {0, 30}}).size()), 1);
        QVERIFY(select(d, {{-20, 0}, {0, 20}}, empty, 2));
        QVERIFY(launch(s, "sketch.op.Chamfer"));
        widget<QComboBox>(s, "sketchEditMethod")->setCurrentText("Equal distance");
        setNumber(s, "distance", "10");
        QVERIFY(previewApply(s, d, "Chamfer"));
        artifact("cm2d-chamfer-apart");
        auto done = d.finish();
        QVERIFY(done);
        QVERIFY(hasLine(*done, {-30, 0}, {-10, 0}, exact));
        QVERIFY(hasLine(*done, {0, 10}, {0, 30}, exact));
        QVERIFY(hasLine(*done, {-10, 0}, {0, 10}, exact));
    }

    // CM-067: Display instance count, selected by default, shows the count on the canvas and
    // is stored with the pattern.
    void displayInstanceCount() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-30, -30}, {30, 30}));
        QVERIFY(d.circle({20, 0}, {22, 0}) >= 0);
        QVERIFY(select(d, {{22, 0}}, {-25, 25}, 1));
        QVERIFY(launch(s, "sketch.op.CircularPattern"));
        auto *shown = widget<QCheckBox>(s, "sketchEdit_display_count");
        QVERIFY(shown->isVisible() && shown->isChecked());
        setNumber(s, "center_x", "0");
        setNumber(s, "center_y", "0");
        setNumber(s, "count", "6");
        QVERIFY(previewApply(s, d, "Circular pattern"));
        d.canvas->grab(); // paints the canvas now, without processing events
        QVERIFY2(d.canvas->instanceCountLabels().contains("6 instances"),
                 qPrintable(d.canvas->instanceCountLabels().join(" | ")));
        artifact("cm2d-display-instance-count");
        auto done = d.finish();
        QVERIFY(done);
        auto parameters =
            done->edits.last().toMap().value("definition").toMap().value("parameters").toMap();
        QVERIFY(parameters.value("display_count").toBool());
        QCOMPARE(countKind(*done, "Circle"), 6);
    }

    // CM-075: Dynamic Mirror turned on with the centerline selected, before drawing; each
    // line and the circle are mirrored as they are made, and the bottom and top lines, which
    // end on the centerline square to it, merge with their mirrors (T3 Tutorial 2).
    void mirrorWhileDrawing() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-90, -10}, {90, 120}));
        const sketch::Vec2 empty{-50, 70};
        auto axis = d.lines({{0, 0}, {0, 110}}, true);
        QCOMPARE(int(axis.size()), 1);
        auto centerline = d.id(axis[0]);
        QVERIFY(select(d, {{0, 50}}, empty, 1));
        QVERIFY(launch(s, "sketch.op.DynamicMirror"));
        QCOMPARE(d.panel->dynamicMirrorAxis(), centerline);
        QCOMPARE(d.canvas->dynamicMirrorLine(), centerline);
        artifact("cm2d-dynamic-mirror-on");
        // Each click of the chain, then the lines the draft should hold once mirrored.
        auto lineRows = [&] { return int(d.rows(0, "Line").size()); };
        d.pick("Line");
        const std::vector<std::pair<sketch::Vec2, int>> chain{{{0, 0}, 1},     {{-75, 0}, 2},
                                                              {{-75, 30}, 4},  {{-25, 30}, 6},
                                                              {{-25, 100}, 8}, {{0, 100}, 9}};
        for (auto [point, lines] : chain) {
            QVERIFY(d.click(point));
            QVERIFY2(wait([&] { return lineRows() == lines && !s.client->outstanding(); }, 10000),
                     qPrintable(QString("%1 lines after (%2, %3), %4 expected")
                                    .arg(lineRows())
                                    .arg(point.x)
                                    .arg(point.y)
                                    .arg(lines)));
        }
        d.panel->endChain();
        QVERIFY(s.idle());
        // The circle and its mirror: Circle tool clicks for the centre and the rim.
        d.pick("Circle");
        QVERIFY(d.click({-55, 15}) && d.click({-45, 15}));
        QVERIFY(
            wait([&] { return int(d.rows(0, "Circle").size()) == 2 && !s.client->outstanding(); },
                 10000));
        artifact("cm2d-dynamic-mirror-drawn");
        // Dynamic Mirror again turns it off; what is drawn next is not mirrored.
        QVERIFY(select(d, {}, empty, 0));
        QVERIFY(launch(s, "sketch.op.DynamicMirror"));
        QVERIFY(d.panel->dynamicMirrorAxis().isEmpty());
        QVERIFY(d.circle({-55, 70}, {-50, 70}) >= 0);
        QVERIFY(s.idle());
        QCOMPARE(int(d.rows(0, "Circle").size()), 3);
        auto done = d.finish();
        QVERIFY(done);
        const double tol = 1e-9;
        QVERIFY(hasLine(*done, {-75, 0}, {75, 0}, tol));
        QVERIFY(hasLine(*done, {-25, 100}, {25, 100}, tol));
        for (double side : {-1., 1.}) {
            QVERIFY(hasLine(*done, {side * 75, 0}, {side * 75, 30}, tol));
            QVERIFY(hasLine(*done, {side * 75, 30}, {side * 25, 30}, tol));
            QVERIFY(hasLine(*done, {side * 25, 30}, {side * 25, 100}, tol));
        }
        QCOMPARE(countKind(*done, "Line"), 8);
        int circles = 0;
        for (auto &e : done->entities)
            if (e.kind == "Circle" && std::abs(std::abs(mm(*done, e.a).x) - 55) <= tol &&
                std::abs(mm(*done, e.a).y - 15) <= tol)
                ++circles;
        QCOMPARE(circles, 2);
        int symmetric = int(std::count_if(done->constraints.begin(), done->constraints.end(),
                                          [](auto &c) { return c.kind == "Symmetric"; }));
        QVERIFY(symmetric >= 4);
    }

    void saveReopen() {
        auto saved = sketch::parse(s.document().value("sketches").toArray());
        QVERIFY(!saved.empty());
        auto path = s.files.filePath("cm2d-open-cases.cadproj");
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
    return run<OpenCasesNative>(argc, argv);
}

#include "open_cases_native.moc"
