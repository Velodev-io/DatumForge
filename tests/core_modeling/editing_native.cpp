// CM2 sketch editing operations, natively. Nothing is seeded: every sketch is drawn with
// pointer clicks on the sketch canvas, the geometry to edit is selected on the canvas
// (a plain click on empty space clears, Ctrl/Cmd-click adds, in click order), and each
// operation is started from its Sketch tab button or flyout. The PropertyManager's options
// are set, the worker previews the candidate, affected constraints are disclosed and must be
// accepted before Apply, and the draft edit is undone and redone before Finish Sketch.
//  1. Sketch Fillet on a corner point and Sketch Chamfer (distance-distance) on two lines.
//  2. Offset Entities on a three-line chain: bidirectional with arc caps.
//  3. Mirror Entities about a centerline, then Dynamic Mirror.
//  4. Linear Sketch Pattern (two directions) and Circular Sketch Pattern.
//  5. Move, Copy, Rotate and Scale Entities.
//  6. Trim Entities: Power trim and Corner, each with its picks on the canvas.
//  7. The sketches are saved and reopened unchanged.
#include "NativeCM5.hpp"
#include <QGroupBox>
#include <QMenu>
#include <QMenuBar>
#include <QToolBar>
#include <QToolButton>

using namespace cad;
using namespace cm5_native;

namespace {
QPoint at(Drawing &d, sketch::Vec2 mm) {
    return d.canvas->screen({mm.x * 1e-3, mm.y * 1e-3}).toPoint();
}
// Clears the selection with a plain click on empty space and Ctrl/Cmd-clicks each position.
// True when exactly `count` entities end up selected.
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
// Starts a command as a user does: from its Sketch tab button or flyout when the tab shows
// it, otherwise from Tools > Sketch Tools (the Sketch tab overflows below about 1500 px).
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
// Insert > Sketch on the Front Plane with Grid snap on, so drawn points land on whole
// millimetres and each result can be checked exactly against the drawn input.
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
// Previews the operation in the PropertyManager, checks the disclosure (accepting it when
// there is one), applies it to the draft and returns the entity count afterwards. The draft
// is undone and redone through the CommandManager. Returns -1 on any refusal.
int previewApply(SessionCM5 &s, Drawing &d, const QString &mode, bool click = true) {
    auto *group = widget<QGroupBox>(s, "lineEditProperties");
    auto *apply = widget<QPushButton>(s, "applyLineEdit");
    auto *disclosure = widget<QListWidget>(s, "lineEditDisclosure");
    auto *consent = widget<QCheckBox>(s, "lineEditConsent");
    if (!group->isVisible() || widget<QComboBox>(s, "lineEditMode")->currentText() != mode) {
        qWarning() << "PropertyManager not showing" << mode << group->isVisible()
                   << widget<QComboBox>(s, "lineEditMode")->currentText();
        return -1;
    }
    int before = d.list->count();
    auto revision = s.client->state().revision;
    QSignalSpy delivered(s.client, &Client::sketchEditPreview);
    if (click) {
        // The PropertyManager lays out its rows for the mode before the button is clicked.
        auto *button = widget<QPushButton>(s, "previewLineEdit");
        if (!wait([&] { return button->height() > 0; })) {
            qWarning() << "Preview button not laid out" << button->geometry();
            return -1;
        }
        QTest::mouseClick(button, Qt::LeftButton);
    }
    if (!wait([&] { return !delivered.empty() && !s.client->outstanding(); })) {
        qWarning() << mode << "preview refused:" << s.client->state().message
                   << widget<QPushButton>(s, "previewLineEdit")->isEnabled()
                   << widget<QLabel>(s, "sketchContext")->text();
        return -1;
    }
    // The preview leaves the draft and the document alone.
    if (d.list->count() != before || s.client->state().revision != revision)
        return -1;
    if (disclosure->count() > 0) {
        if (apply->isEnabled() || !consent->isVisible()) {
            qWarning() << mode << "applies without the constraint decision";
            return -1;
        }
        consent->setChecked(true);
    }
    if (!apply->isEnabled())
        return -1;
    QTest::mouseClick(apply, Qt::LeftButton);
    int after = d.list->count();
    if (after == before && mode != "Move" && mode != "Rotate" && mode != "Scale") {
        qWarning() << mode << "applied nothing";
        return -1;
    }
    s.window->command("undo")->trigger();
    if (d.list->count() != before)
        return -1;
    s.window->command("redo")->trigger();
    if (d.list->count() != after)
        return -1;
    return after;
}
int countKind(const sketch::Sketch &s, const QString &kind, bool construction = false) {
    return int(std::count_if(s.entities.begin(), s.entities.end(), [&](auto &e) {
        return e.kind == kind && e.construction == construction;
    }));
}
sketch::Vec2 pointOf(const sketch::Sketch &s, const QString &id) {
    return s.entity(id).point;
}
// The lines of a sketch as their end points in millimetres.
std::vector<std::pair<sketch::Vec2, sketch::Vec2>> linesOf(const sketch::Sketch &s) {
    std::vector<std::pair<sketch::Vec2, sketch::Vec2>> found;
    for (auto &e : s.entities)
        if (e.kind == "Line" && !e.construction) {
            auto a = pointOf(s, e.a), b = pointOf(s, e.b);
            found.push_back({{a.x * 1e3, a.y * 1e3}, {b.x * 1e3, b.y * 1e3}});
        }
    return found;
}

bool hasLine(const sketch::Sketch &s, sketch::Vec2 p, sketch::Vec2 q, double tol = 1e-6) {
    auto near = [&](sketch::Vec2 a, sketch::Vec2 b) {
        return std::hypot(a.x - b.x, a.y - b.y) <= tol;
    };
    for (auto [a, b] : linesOf(s))
        if ((near(a, p) && near(b, q)) || (near(a, q) && near(b, p)))
            return true;
    QStringList all;
    for (auto [a, b] : linesOf(s))
        all.append(QString("(%1, %2)-(%3, %4)").arg(a.x).arg(a.y).arg(b.x).arg(b.y));
    qWarning() << "No line" << p.x << p.y << "-" << q.x << q.y << "among" << all;
    return false;
}
} // namespace

class EditingNative : public QObject {
    Q_OBJECT
    SessionCM5 s;
    std::vector<QString> finished;
    void artifact(const QString &name) {
        if (!qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR"))
            return;
        auto out = qEnvironmentVariable("CAD_ARTIFACT_DIR");
        QDir().mkpath(out);
        s.window->grab().save(out + "/" + name + ".png");
    }

  private slots:
    void initTestCase() {
        QVERIFY(s.start());
    }
    // A failed step leaves its sketch open; discard it so the next test starts clean.
    void cleanup() {
        auto *panel = s.window->findChild<SketchPanel *>();
        if (panel->active()) {
            panel->discard();
            s.idle();
        }
    }

    // The commands, the PropertyManager each opens and the preview's stale-safety.
    void controls() {
        const QStringList commands{
            "sketch.op.Fillet",          "sketch.op.Chamfer",       "sketch.op.Offset",
            "sketch.op.Mirror",          "sketch.op.DynamicMirror", "sketch.op.LinearPattern",
            "sketch.op.CircularPattern", "sketch.op.Move",          "sketch.op.Copy",
            "sketch.op.Rotate",          "sketch.op.Scale"};
        for (auto &id : commands)
            QVERIFY2(!s.window->command(id)->isEnabled(), qPrintable(id + " outside a sketch"));
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -10}, {50, 40}));
        QCOMPARE(int(d.lines({{0, 0}, {40, 0}, {40, 30}}).size()), 2);
        auto *group = widget<QGroupBox>(s, "lineEditProperties");
        auto *mode = widget<QComboBox>(s, "lineEditMode");
        struct Expect {
            const char *command, *title, *mode;
            QStringList shown, hidden;
        };
        for (auto &e :
             std::vector<Expect>{{"sketch.op.Fillet",
                                  "Sketch Fillet / Chamfer",
                                  "Fillet",
                                  {"sketchEdit_radius", "sketchEdit_shared_radius"},
                                  {"sketchEditMethod", "lineEditPickX", "sketchEdit_distance"}},
                                 {"sketch.op.Chamfer",
                                  "Sketch Fillet / Chamfer",
                                  "Chamfer",
                                  {"sketchEditMethod", "sketchEdit_distance"},
                                  {"sketchEdit_radius", "sketchEdit_distance2"}},
                                 {"sketch.op.Offset",
                                  "Offset Entities",
                                  "Offset entities",
                                  {"sketchEdit_distance", "sketchEdit_reverse",
                                   "sketchEdit_bidirectional", "sketchEdit_make_construction"},
                                  {"sketchEditCaps", "sketchEdit_radius"}},
                                 {"sketch.op.Mirror",
                                  "Mirror Entities",
                                  "Mirror",
                                  {"sketchEditMirrorLine", "sketchEdit_copy"},
                                  {"sketchEdit_distance"}},
                                 {"sketch.op.LinearPattern",
                                  "Sketch Pattern",
                                  "Linear pattern",
                                  {"sketchEdit_count1", "sketchEdit_spacing1", "sketchEdit_angle1",
                                   "sketchEdit_count2", "sketchEdit_spacing2", "sketchEdit_angle2"},
                                  {"sketchEdit_count", "sketchEdit_sweep"}},
                                 {"sketch.op.CircularPattern",
                                  "Sketch Pattern",
                                  "Circular pattern",
                                  {"sketchEdit_center_x", "sketchEdit_count", "sketchEdit_sweep",
                                   "sketchEdit_equal_spacing"},
                                  {"sketchEdit_spacing", "sketchEdit_count1"}},
                                 {"sketch.op.Rotate",
                                  "Move Entities",
                                  "Rotate",
                                  {"sketchEdit_center_x", "sketchEdit_angle", "sketchEdit_copy"},
                                  {"sketchEdit_delta_x", "sketchEdit_factor"}},
                                 {"sketch.op.Scale",
                                  "Move Entities",
                                  "Scale",
                                  {"sketchEdit_base_x", "sketchEdit_factor", "sketchEdit_copy"},
                                  {"sketchEdit_angle", "sketchEdit_delta_x"}}}) {
            QVERIFY(launch(s, e.command));
            QVERIFY(wait([&] { return group->isVisible(); }));
            QCOMPARE(group->title(), QString(e.title));
            QCOMPARE(mode->currentText(), QString(e.mode));
            QTest::qWait(10);
            for (auto &name : e.shown)
                QVERIFY2(s.window->findChild<QWidget *>(name)->isVisible(),
                         qPrintable(name + " hidden for " + e.mode));
            for (auto &name : e.hidden)
                QVERIFY2(!s.window->findChild<QWidget *>(name)->isVisible(),
                         qPrintable(name + " shown for " + e.mode));
        }
        // Mirror keeps the original by default; Rotate and Scale move it.
        QVERIFY(!widget<QCheckBox>(s, "sketchEdit_copy")->isChecked());
        // Bidirectional offsets offer the end caps; unequal circular spacing its angle.
        QVERIFY(launch(s, "sketch.op.Offset"));
        setCheck(s, "bidirectional", true);
        QTest::qWait(10);
        QVERIFY(widget<QComboBox>(s, "sketchEditCaps")->isVisible());
        QVERIFY(launch(s, "sketch.op.CircularPattern"));
        setCheck(s, "equal_spacing", false);
        QTest::qWait(10);
        QVERIFY(widget<QLineEdit>(s, "sketchEdit_spacing")->isVisible());
        setCheck(s, "equal_spacing", true);
        // Changing an option while a preview is in flight discards it: it is never
        // delivered, nothing can be applied and the draft is unchanged.
        QVERIFY(select(d, {{40, 0}}, {10, 30}, 1));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        setNumber(s, "radius", "5");
        QTest::qWait(10);
        int before = d.list->count();
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        QTest::mouseClick(widget<QPushButton>(s, "previewLineEdit"), Qt::LeftButton);
        setNumber(s, "radius", "6");
        QVERIFY(wait([&] { return !s.client->outstanding(); }));
        QTest::qWait(50);
        QCOMPARE(delivered.count(), 0);
        QVERIFY(!widget<QPushButton>(s, "applyLineEdit")->isEnabled());
        QCOMPARE(widget<QListWidget>(s, "lineEditDisclosure")->count(), 0);
        QCOMPARE(d.list->count(), before);
        // Cancel with no preview pending closes the operation.
        QTest::mouseClick(widget<QPushButton>(s, "cancelLineEdit"), Qt::LeftButton);
        QVERIFY(!group->isVisible());
        QCOMPARE(s.window->findChild<SketchPanel *>()->editOperationFamily(), QString());
        s.window->findChild<SketchPanel *>()->discard();
        QVERIFY(s.idle());
    }

    void filletAndChamfer() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -10}, {230, 50}));
        QCOMPARE(int(d.lines({{0, 0}, {40, 0}, {40, 30}}).size()), 2);
        QCOMPARE(int(d.lines({{60, 0}, {100, 0}, {100, 30}}).size()), 2);
        QCOMPARE(int(d.lines({{120, 0}, {160, 0}, {160, 30}}).size()), 2);
        QCOMPARE(int(d.lines({{180, 0}, {220, 0}, {220, 30}}).size()), 2);
        // Sketch Fillet on the corner point: the two lines are trimmed back and an arc
        // tangent to both replaces the corner.
        QVERIFY(select(d, {{40, 0}}, {20, 40}, 1));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        QCOMPARE(widget<QComboBox>(s, "lineEditSource")->currentData().toString(),
                 d.list->selectedItems().front()->data(Qt::UserRole).toString());
        setNumber(s, "radius", "5");
        QVERIFY(previewApply(s, d, "Fillet") > 0);
        artifact("cm2-fillet-applied");
        // Sketch Chamfer, distance-distance, on two lines picked in order.
        QVERIFY(select(d, {{80, 0}, {100, 15}}, {20, 40}, 2));
        QVERIFY(launch(s, "sketch.op.Chamfer"));
        widget<QComboBox>(s, "sketchEditMethod")->setCurrentText("Unequal distance");
        QVERIFY(widget<QLineEdit>(s, "sketchEdit_distance2")->isVisible());
        QVERIFY(!widget<QLineEdit>(s, "sketchEdit_distance")->isVisible());
        setNumber(s, "distance1", "6");
        setNumber(s, "distance2", "4");
        QVERIFY(previewApply(s, d, "Chamfer") > 0);
        // Equal distance, 5 mm.
        QVERIFY(select(d, {{140, 0}, {160, 15}}, {20, 40}, 2));
        QVERIFY(launch(s, "sketch.op.Chamfer"));
        widget<QComboBox>(s, "sketchEditMethod")->setCurrentText("Equal distance");
        setNumber(s, "distance", "5");
        QVERIFY(previewApply(s, d, "Chamfer") > 0);
        // Angle distance: 6 mm along the first line at 45 degrees.
        QVERIFY(select(d, {{200, 0}, {220, 15}}, {20, 40}, 2));
        QVERIFY(launch(s, "sketch.op.Chamfer"));
        widget<QComboBox>(s, "sketchEditMethod")->setCurrentText("Angle distance");
        QVERIFY(widget<QLineEdit>(s, "sketchEdit_angle")->isVisible());
        setNumber(s, "distance1", "6");
        setNumber(s, "angle", "45");
        QVERIFY(previewApply(s, d, "Chamfer") > 0);
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        QCOMPARE(countKind(*done, "Arc"), 1);
        for (auto &e : done->entities)
            if (e.kind == "Arc")
                checkNear(e.radius, .005, 1e-9);
        // The chamfer line joins (94, 0) and (100, 4).
        QVERIFY(hasLine(*done, {94, 0}, {100, 4}));
        QVERIFY(hasLine(*done, {155, 0}, {160, 5}));
        QVERIFY(hasLine(*done, {214, 0}, {220, 6}));
        QVERIFY(hasLine(*done, {0, 0}, {35, 0}));
        QVERIFY(hasLine(*done, {40, 5}, {40, 30}));
    }

    void offsetChain() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-20, -20}, {60, 90}));
        QCOMPARE(int(d.lines({{0, 0}, {30, 0}, {30, 20}, {0, 20}}).size()), 3);
        QCOMPARE(int(d.lines({{0, 40}, {30, 40}}).size()), 1);
        QCOMPARE(int(d.lines({{0, 60}, {30, 60}}).size()), 1);
        QCOMPARE(int(d.lines({{0, 80}, {30, 80}}).size()), 1);
        QVERIFY(select(d, {{15, 0}, {30, 10}, {15, 20}}, {15, 10}, 3));
        QVERIFY(launch(s, "sketch.op.Offset"));
        setNumber(s, "distance", "4");
        setCheck(s, "bidirectional", true);
        QVERIFY(widget<QComboBox>(s, "sketchEditCaps")->isVisible());
        widget<QComboBox>(s, "sketchEditCaps")->setCurrentText("Arc");
        int before = d.list->count();
        QVERIFY(previewApply(s, d, "Offset entities") > before);
        // A single line, one side, its base made construction.
        auto offsetOne = [&](sketch::Vec2 on, bool reverse, bool both, bool construction,
                             const QString &caps) {
            if (!select(d, {on}, {15, 10}, 1) || !launch(s, "sketch.op.Offset"))
                return false;
            setNumber(s, "distance", "4");
            setCheck(s, "reverse", reverse);
            setCheck(s, "bidirectional", both);
            setCheck(s, "make_construction", construction);
            if (both)
                widget<QComboBox>(s, "sketchEditCaps")->setCurrentText(caps);
            return previewApply(s, d, "Offset entities") > 0;
        };
        QVERIFY(offsetOne({15, 40}, false, false, true, {}));
        // The same offset of a second line, reversed.
        QVERIFY(offsetOne({15, 60}, true, false, false, {}));
        // Both sides with line caps.
        QVERIFY(offsetOne({15, 80}, false, true, false, "Line"));
        artifact("cm2-offset-applied");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        // Both sides of the three-line chain with two arc caps; one offset each of the next
        // two lines; both sides of the last with two line caps.
        QCOMPARE(countKind(*done, "Line"), 17);
        QCOMPARE(countKind(*done, "Line", true), 1);
        QCOMPARE(countKind(*done, "Arc"), 2);
        bool above = hasLine(*done, {0, 44}, {30, 44});
        QVERIFY(above || hasLine(*done, {0, 36}, {30, 36}));
        QVERIFY(above ? hasLine(*done, {0, 56}, {30, 56}) : hasLine(*done, {0, 64}, {30, 64}));
        for (auto [p, q] :
             std::initializer_list<std::pair<sketch::Vec2, sketch::Vec2>>{{{0, 76}, {30, 76}},
                                                                          {{0, 84}, {30, 84}},
                                                                          {{0, 76}, {0, 84}},
                                                                          {{30, 76}, {30, 84}}})
            QVERIFY(hasLine(*done, p, q));
        // An open chain's offsets end square with its ends, joined by the arc caps.
        for (auto [p, q] :
             std::initializer_list<std::pair<sketch::Vec2, sketch::Vec2>>{{{0, -4}, {34, -4}},
                                                                          {{34, -4}, {34, 24}},
                                                                          {{34, 24}, {0, 24}},
                                                                          {{0, 4}, {26, 4}},
                                                                          {{26, 4}, {26, 16}},
                                                                          {{26, 16}, {0, 16}}})
            QVERIFY(hasLine(*done, p, q));
        for (auto &e : done->entities)
            if (e.kind == "Arc")
                checkNear(e.radius, .004, 1e-12);
    }

    void mirror() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-40, -20}, {40, 40}));
        QCOMPARE(int(d.lines({{0, -10}, {0, 35}}, true).size()), 1);
        QCOMPARE(int(d.lines({{10, 0}, {25, 15}}).size()), 1);
        QCOMPARE(int(d.lines({{8, 25}, {20, 28}}).size()), 1);
        // Mirror Entities: the line, then the centerline it mirrors about.
        QVERIFY(select(d, {{17.5, 7.5}, {0, 20}}, {-20, 30}, 2));
        QVERIFY(launch(s, "sketch.op.Mirror"));
        QVERIFY(widget<QComboBox>(s, "sketchEditMirrorLine")->isVisible());
        QVERIFY(previewApply(s, d, "Mirror") > 0);
        // Dynamic Mirror on the second line about the same centerline.
        QVERIFY(select(d, {{14, 26.5}, {0, 20}}, {-20, 30}, 2));
        QVERIFY(launch(s, "sketch.op.DynamicMirror"));
        QVERIFY(previewApply(s, d, "Dynamic mirror") > 0);
        artifact("cm2-mirror-applied");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        QVERIFY(hasLine(*done, {-10, 0}, {-25, 15}));
        QVERIFY(hasLine(*done, {-8, 25}, {-20, 28}));
        QVERIFY(std::any_of(done->constraints.begin(), done->constraints.end(),
                            [](auto &c) { return c.kind == "Symmetric"; }));
    }

    void patterns() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -40}, {100, 40}));
        QVERIFY(d.circle({0, 0}, {3, 0}) >= 0);
        QCOMPARE(int(d.lines({{60, 0}, {70, 0}}).size()), 1);
        // Linear Sketch Pattern: 3 along X at 10 mm by 2 along Y at 12 mm.
        QVERIFY(select(d, {{0, 3}}, {40, 30}, 1));
        QVERIFY(launch(s, "sketch.op.LinearPattern"));
        setNumber(s, "count1", "3");
        setNumber(s, "spacing1", "10");
        setNumber(s, "angle1", "0");
        setNumber(s, "count2", "2");
        setNumber(s, "spacing2", "12");
        setNumber(s, "angle2", "90");
        QVERIFY(previewApply(s, d, "Linear pattern") > 0);
        // Circular Sketch Pattern: 4 instances over 360 degrees about (50, 0).
        QVERIFY(select(d, {{65, 0}}, {40, 30}, 1));
        QVERIFY(launch(s, "sketch.op.CircularPattern"));
        QCOMPARE(widget<QLineEdit>(s, "sketchEdit_sweep")->text(), QString("360"));
        QVERIFY(!widget<QLineEdit>(s, "sketchEdit_spacing")->isVisible());
        setNumber(s, "center_x", "50");
        setNumber(s, "center_y", "0");
        setNumber(s, "count", "4");
        QVERIFY(previewApply(s, d, "Circular pattern") > 0);
        artifact("cm2-patterns-applied");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        QCOMPARE(countKind(*done, "Circle"), 6);
        QCOMPARE(countKind(*done, "Line"), 4);
        QVERIFY(hasLine(*done, {50, 10}, {50, 20}));
        QVERIFY(hasLine(*done, {40, 0}, {30, 0}));
    }

    void transforms() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-40, -40}, {60, 60}));
        QCOMPARE(int(d.lines({{10, 0}, {20, 0}}).size()), 1);
        // Move: the line goes 5 mm up.
        QVERIFY(select(d, {{15, 0}}, {-20, 40}, 1));
        QVERIFY(launch(s, "sketch.op.Move"));
        setNumber(s, "delta_x", "0");
        setNumber(s, "delta_y", "5");
        QVERIFY(previewApply(s, d, "Move") > 0);
        // Copy: a copy 10 mm further up.
        QVERIFY(select(d, {{15, 5}}, {-20, 40}, 1));
        QVERIFY(launch(s, "sketch.op.Copy"));
        setNumber(s, "delta_x", "0");
        setNumber(s, "delta_y", "10");
        QVERIFY(previewApply(s, d, "Copy") > 0);
        // Rotate the copy 90 degrees about the origin.
        QVERIFY(select(d, {{15, 15}}, {-20, 40}, 1));
        QVERIFY(launch(s, "sketch.op.Rotate"));
        setNumber(s, "center_x", "0");
        setNumber(s, "center_y", "0");
        setNumber(s, "angle", "90");
        setCheck(s, "copy", false);
        QVERIFY(previewApply(s, d, "Rotate") > 0);
        // Scale the moved line by 2 about the origin, keeping the original.
        QVERIFY(select(d, {{15, 5}}, {-20, 40}, 1));
        QVERIFY(launch(s, "sketch.op.Scale"));
        setNumber(s, "base_x", "0");
        setNumber(s, "base_y", "0");
        setNumber(s, "factor", "2");
        setCheck(s, "copy", true);
        QVERIFY(previewApply(s, d, "Scale") > 0);
        artifact("cm2-transforms-applied");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        QCOMPARE(countKind(*done, "Line"), 3);
        QVERIFY(hasLine(*done, {10, 5}, {20, 5}));
        QVERIFY(hasLine(*done, {-15, 10}, {-15, 20}));
        QVERIFY(hasLine(*done, {20, 10}, {40, 10}));
    }

    void powerTrimAndCorner() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -25}, {70, 30}));
        QCOMPARE(int(d.lines({{0, 0}, {30, 0}}).size()), 1);
        QCOMPARE(int(d.lines({{20, -10}, {20, 10}}).size()), 1);
        QCOMPARE(int(d.lines({{40, -15}, {55, -15}}).size()), 1);
        QCOMPARE(int(d.lines({{60, -10}, {60, 5}}).size()), 1);
        auto *mode = widget<QComboBox>(s, "lineEditMode");
        auto *source = widget<QComboBox>(s, "lineEditSource");
        auto *boundaries = widget<QListWidget>(s, "lineEditBoundaries");
        // Lines are identified by Ctrl/Cmd-clicking them on the canvas.
        auto picked = [&](sketch::Vec2 on) {
            d.pick("Select / drag");
            QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {10, 20}));
            QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::ControlModifier, at(d, on));
            auto chosen = d.list->selectedItems();
            return chosen.size() == 1 ? chosen.front()->data(Qt::UserRole).toString() : QString();
        };
        // Power trim: the horizontal line's part beyond the vertical one goes. Empty
        // boundaries use every curve.
        auto trimmed = picked({5, 0});
        QVERIFY(!trimmed.isEmpty());
        d.pick("Trim / extend");
        mode->setCurrentText("Power trim");
        source->setCurrentIndex(source->findData(trimmed));
        boundaries->clearSelection();
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {26, 0}));
        QVERIFY(previewApply(s, d, "Power trim", false) > 0);
        // Corner: the two separate lines meet; a click on each marks the part to keep.
        auto horizontal = picked({50, -15}), vertical = picked({60, -5});
        QVERIFY(!horizontal.isEmpty() && !vertical.isEmpty() && horizontal != vertical);
        d.pick("Trim / extend");
        mode->setCurrentText("Corner");
        source->setCurrentIndex(source->findData(horizontal));
        for (int i = 0; i < boundaries->count(); ++i)
            boundaries->item(i)->setSelected(boundaries->item(i)->data(Qt::UserRole) == vertical);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {45, -15}));
        QVERIFY(widget<QLabel>(s, "sketchContext")->text().contains("second curve"));
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {60, 0}));
        QVERIFY(previewApply(s, d, "Corner", false) > 0);
        artifact("cm2-corner-applied");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        QVERIFY(hasLine(*done, {0, 0}, {20, 0}));
        QVERIFY(hasLine(*done, {40, -15}, {60, -15}));
        QVERIFY(hasLine(*done, {60, -15}, {60, 5}));
    }

    void saveReopen() {
        auto saved = sketch::parse(s.document().value("sketches").toArray());
        QCOMPARE(int(saved.size()), int(finished.size()));
        auto path = s.files.filePath("cm2-editing.cadproj");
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
    return run<EditingNative>(argc, argv);
}

#include "editing_native.moc"
