// CM2-B engine gaps, natively. Nothing is seeded: every sketch is drawn with pointer clicks on
// the sketch canvas, geometry is selected on the canvas (a plain click on empty space clears,
// Ctrl/Cmd-click adds, in click order) and each command starts from its Sketch tab button,
// flyout or Tools > Sketch Tools.
//  1. The CM2 commands have their own icons; the PropertyManager offers Keep constrained
//     corners and Instances to Skip.
//  2. Linear Sketch Pattern with Instances to Skip: a previewed instance clicked on the canvas
//     is skipped and previewed again; the list unchecks and restores another. Edit Sketch
//     Pattern then reopens it from an instance with its parameters, which are changed.
//  3. Circular Sketch Pattern with an instance skipped from the list.
//  4. Sketch Chamfer that removes a relation: the PropertyManager lists it and Apply waits for
//     the user's confirmation (CM-057).
//  5. Sketch Fillet with Keep constrained corners: the Fixed corner survives as a virtual sharp.
//  6. Fillets that share one radius (several corners), line/arc, arc/arc and spline/line.
//  7. Offset Entities on the converted outer loop of a model face, and on one converted edge.
//  8. The sketches are saved and reopened; the pattern is edited again after reopening.
#include "NativeCM5.hpp"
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
// Clicks Preview and waits for the worker's candidate. True when one was delivered.
bool preview(SessionCM5 &s, QSignalSpy &delivered, int expected) {
    auto *button = widget<QPushButton>(s, "previewLineEdit");
    if (!wait([&] {
            return button->height() > 0 && button->isEnabled() && !s.client->outstanding();
        }))
        return false;
    QTest::mouseClick(button, Qt::LeftButton);
    if (!wait([&] { return delivered.count() >= expected && !s.client->outstanding(); })) {
        qWarning() << "Preview refused:" << s.client->state().message
                   << widget<QLabel>(s, "sketchContext")->text();
        return false;
    }
    return true;
}
// As editing_native's previewApply: preview, accept a disclosure, apply, undo and redo.
int previewApply(SessionCM5 &s, Drawing &d, const QString &mode) {
    auto *group = widget<QGroupBox>(s, "lineEditProperties");
    auto *apply = widget<QPushButton>(s, "applyLineEdit");
    auto *disclosure = widget<QListWidget>(s, "lineEditDisclosure");
    auto *consent = widget<QCheckBox>(s, "lineEditConsent");
    if (!group->isVisible() || widget<QComboBox>(s, "lineEditMode")->currentText() != mode) {
        qWarning() << "PropertyManager not showing" << mode;
        return -1;
    }
    int before = d.list->count();
    QSignalSpy delivered(s.client, &Client::sketchEditPreview);
    if (!preview(s, delivered, 1))
        return -1;
    if (disclosure->count() > 0) {
        if (apply->isEnabled() || !consent->isVisible())
            return -1;
        consent->setChecked(true);
    }
    if (!apply->isEnabled())
        return -1;
    QTest::mouseClick(apply, Qt::LeftButton);
    int after = d.list->count();
    if (after == before) {
        qWarning() << mode << "applied nothing";
        return -1;
    }
    s.window->command("undo")->trigger();
    if (d.list->count() != before)
        return -1;
    s.window->command("redo")->trigger();
    return d.list->count() == after ? after : -1;
}
int countKind(const sketch::Sketch &s, const QString &kind, bool construction = false) {
    return int(std::count_if(s.entities.begin(), s.entities.end(), [&](auto &e) {
        return e.kind == kind && e.construction == construction;
    }));
}
sketch::Vec2 mm(const sketch::Sketch &s, const QString &point) {
    auto p = s.entity(point).point;
    return {p.x * 1e3, p.y * 1e3};
}
bool hasCircleAt(const sketch::Sketch &s, sketch::Vec2 centre) {
    for (auto &e : s.entities)
        if (e.kind == "Circle" &&
            std::hypot(mm(s, e.a).x - centre.x, mm(s, e.a).y - centre.y) < 1e-6)
            return true;
    return false;
}
bool hasLine(const sketch::Sketch &s, sketch::Vec2 p, sketch::Vec2 q, double tol = 1e-6) {
    auto near = [&](sketch::Vec2 a, sketch::Vec2 b) {
        return std::hypot(a.x - b.x, a.y - b.y) <= tol;
    };
    for (auto &e : s.entities)
        if (e.kind == "Line" && !e.construction) {
            auto a = mm(s, e.a), b = mm(s, e.b);
            if ((near(a, p) && near(b, q)) || (near(a, q) && near(b, p)))
                return true;
        }
    qWarning() << "No line" << p.x << p.y << "-" << q.x << q.y;
    return false;
}
QCborMap patternRecord(const sketch::Sketch &s) {
    for (auto value : s.edits)
        if (value.toMap().contains(QStringLiteral("definition")))
            return value.toMap();
    return {};
}
QList<int> skippedOf(const QCborMap &record) {
    QList<int> out;
    for (auto v : record.value("definition").toMap().value("skip").toArray())
        out.append(int(v.toInteger()));
    return out;
}
QListWidgetItem *skipItem(SessionCM5 &s, int index) {
    auto *list = widget<QListWidget>(s, "sketchEditSkip");
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->data(Qt::UserRole).toInt() == index)
            return list->item(i);
    return nullptr;
}
sketch::Sketch sketchOf(SessionCM5 &s, const QString &id) {
    for (auto &sk : sketch::parse(s.document().value("sketches").toArray()))
        if (sk.id == id)
            return sk;
    return {};
}
// The one candidate of the selected conversion source of `type` whose centre is at height
// `z` (metres).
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
// Reference Geometry > Edit supports: Convert Entities of the box's top face into a new
// sketch. Returns the new sketch's id.
QString convertTopFace(SessionCM5 &s, const QString &box) {
    bool applied = false;
    auto modal = test::whenModal(
        s.window.get(),
        [&](QDialog *dialog) {
            dialog->findChild<QComboBox *>("supportKind")->setCurrentText("Convert Entities");
            auto *target = dialog->findChild<QComboBox *>("supportTarget");
            target->setCurrentIndex(target->findData(QString()));
            auto *box0 = dialog->findChild<QComboBox *>("supportReference0");
            int row = -1;
            for (int i = 0; i < box0->count(); ++i) {
                auto m = box0->itemData(i).value<QCborMap>();
                if (m.value("object") == box && m.value("role") == "Face")
                    row = i;
            }
            auto *addSource = dialog->findChild<QPushButton *>("supportAddSource");
            if (row < 0) {
                dialog->reject();
                return;
            }
            box0->setCurrentIndex(row);
            if (!wait([&] { return addSource->isEnabled(); })) {
                dialog->reject();
                return;
            }
            addSource->click();
            if (!chooseAtTop(s, dialog, 0, "Plane", .01)) {
                qWarning() << "Top face candidate not found";
                dialog->reject();
                return;
            }
            QTest::mouseClick(dialog->findChild<QPushButton *>("supportPreview"), Qt::LeftButton);
            auto *apply = dialog->findChild<QPushButton *>("supportApply");
            if (!wait([&] { return apply->isEnabled(); })) {
                qWarning() << "Conversion preview refused:"
                           << dialog->findChild<QLabel *>("supportStatus")->text();
                dialog->reject();
                return;
            }
            QTest::mouseClick(apply, Qt::LeftButton);
            applied = wait([&] { return !dialog->isVisible(); });
        },
        "supportEditor");
    s.window->command("supports.edit")->trigger();
    if (!s.idle() || !applied)
        return {};
    auto supports = model::editableSupports(s.document());
    return supports.conversions.size() == 1 ? supports.conversions[0].sketch : QString();
}
const QStringList cm2Commands{"sketch.op.Fillet",
                              "sketch.op.Chamfer",
                              "sketch.op.Offset",
                              "sketch.op.Mirror",
                              "sketch.op.DynamicMirror",
                              "sketch.op.LinearPattern",
                              "sketch.op.CircularPattern",
                              "sketch.op.EditPattern",
                              "sketch.op.Move",
                              "sketch.op.Copy",
                              "sketch.op.Rotate",
                              "sketch.op.Scale"};
} // namespace

class EngineGapsNative : public QObject {
    Q_OBJECT
    SessionCM5 s;
    QString patternSketch;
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
    void cleanup() {
        auto *panel = s.window->findChild<SketchPanel *>();
        if (panel->active()) {
            panel->discard();
            s.idle();
        }
    }

    // Each CM2 command has its own glyph, distinct from every other; the new options show.
    void iconsAndOptions() {
        QImage sheet(24 * int(cm2Commands.size()), 24, QImage::Format_ARGB32);
        sheet.fill(Qt::white);
        QPainter painter(&sheet);
        QSet<QByteArray> seen;
        for (int i = 0; i < cm2Commands.size(); ++i) {
            auto *action = s.window->command(cm2Commands[i]);
            QVERIFY2(action, qPrintable(cm2Commands[i]));
            QVERIFY2(hasCommandIcon(cm2Commands[i]), qPrintable(cm2Commands[i]));
            auto image =
                action->icon().pixmap(24, 24).toImage().convertToFormat(QImage::Format_ARGB32);
            int ink = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    ink += qAlpha(image.pixel(x, y)) > 0;
            QVERIFY2(ink > 20, qPrintable(cm2Commands[i] + " has no glyph"));
            QByteArray bytes(reinterpret_cast<const char *>(image.constBits()),
                             image.sizeInBytes());
            QVERIFY2(!seen.contains(bytes), qPrintable(cm2Commands[i] + " repeats a glyph"));
            seen.insert(bytes);
            painter.drawImage(24 * i, 0, image);
        }
        painter.end();
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            QDir().mkpath(qEnvironmentVariable("CAD_ARTIFACT_DIR"));
            sheet.scaled(sheet.size() * 4)
                .save(qEnvironmentVariable("CAD_ARTIFACT_DIR") + "/cm2-command-icons.png");
        }
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -10}, {50, 40}));
        QCOMPARE(int(d.lines({{0, 0}, {40, 0}, {40, 30}}).size()), 2);
        QVERIFY(!s.window->command("sketch.op.EditPattern")->isEnabled());
        QVERIFY(launch(s, "sketch.op.Fillet"));
        QVERIFY(wait([&] { return widget<QCheckBox>(s, "sketchEdit_keep_corner")->isVisible(); }));
        QVERIFY(!widget<QListWidget>(s, "sketchEditSkip")->isVisible());
        QVERIFY(launch(s, "sketch.op.LinearPattern"));
        setNumber(s, "count1", "3");
        setNumber(s, "count2", "2");
        QTest::qWait(10);
        auto *skip = widget<QListWidget>(s, "sketchEditSkip");
        QVERIFY(skip->isVisible());
        QVERIFY(!widget<QCheckBox>(s, "sketchEdit_keep_corner")->isVisible());
        QCOMPARE(skip->count(), 5);
        QCOMPARE(skip->item(0)->text(), QString("Instance (1, 2)"));
        QCOMPARE(skip->item(4)->text(), QString("Instance (3, 2)"));
        QVERIFY(launch(s, "sketch.op.CircularPattern"));
        setNumber(s, "count", "6");
        QTest::qWait(10);
        QCOMPARE(skip->count(), 5);
        QCOMPARE(skip->item(0)->text(), QString("Instance 2"));
        s.window->findChild<SketchPanel *>()->discard();
        QVERIFY(s.idle());
    }

    void linearSkipAndEdit() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -20}, {60, 20}));
        QVERIFY(d.circle({0, 0}, {3, 0}) >= 0);
        QVERIFY(select(d, {{0, 3}}, {25, 15}, 1));
        QVERIFY(launch(s, "sketch.op.LinearPattern"));
        setNumber(s, "count1", "4");
        setNumber(s, "spacing1", "10");
        setNumber(s, "angle1", "0");
        setNumber(s, "count2", "1");
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        QVERIFY(preview(s, delivered, 1));
        // A plain click on the previewed third instance skips it and previews again.
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {20, 3}));
        QVERIFY(wait([&] { return delivered.count() >= 2 && !s.client->outstanding(); }));
        QVERIFY(skipItem(s, 2) && skipItem(s, 2)->checkState() == Qt::Unchecked);
        artifact("cm2b-pattern-instance-skipped");
        // The list unchecks another instance and restores it.
        skipItem(s, 1)->setCheckState(Qt::Unchecked);
        QVERIFY(!widget<QPushButton>(s, "applyLineEdit")->isEnabled());
        skipItem(s, 1)->setCheckState(Qt::Checked);
        QVERIFY(previewApply(s, d, "Linear pattern") > 0);
        // Edit Sketch Pattern from an instance: the stored parameters fill the fields.
        QVERIFY(select(d, {{30, 3}}, {25, 15}, 1));
        QVERIFY(wait([&] { return s.window->command("sketch.op.EditPattern")->isEnabled(); }));
        QVERIFY(launch(s, "sketch.op.EditPattern"));
        auto *group = widget<QGroupBox>(s, "lineEditProperties");
        QVERIFY(wait([&] { return group->isVisible(); }));
        QCOMPARE(group->title(), QString("Edit Sketch Pattern"));
        QVERIFY(!widget<QComboBox>(s, "lineEditMode")->isEnabled());
        QCOMPARE(widget<QLineEdit>(s, "sketchEdit_count1")->text(), QString("4"));
        QCOMPARE(widget<QLineEdit>(s, "sketchEdit_spacing1")->text(), QString("10"));
        QVERIFY(skipItem(s, 2) && skipItem(s, 2)->checkState() == Qt::Unchecked);
        QVERIFY(!widget<QComboBox>(s, "lineEditSource")->isVisible());
        setNumber(s, "count1", "5");
        setNumber(s, "spacing1", "12");
        QVERIFY(previewApply(s, d, "Linear pattern") > 0);
        artifact("cm2b-pattern-edited");
        auto done = d.finish();
        QVERIFY(done);
        patternSketch = done->id;
        finished.push_back(done->id);
        QCOMPARE(countKind(*done, "Circle"), 4);
        for (sketch::Vec2 c : {sketch::Vec2{0, 0}, {12, 0}, {36, 0}, {48, 0}})
            QVERIFY(hasCircleAt(*done, c));
        QVERIFY(!hasCircleAt(*done, {24, 0}));
        auto record = patternRecord(*done);
        QCOMPARE(skippedOf(record), QList<int>{2});
        int records = 0;
        for (auto value : done->edits)
            records += value.toMap().contains(QStringLiteral("definition"));
        QCOMPARE(records, 1);
    }

    void circularSkip() {
        Drawing d(s);
        QVERIFY(begin(s, d, {20, -20}, {80, 20}));
        QCOMPARE(int(d.lines({{55, 0}, {65, 0}}).size()), 1);
        QVERIFY(select(d, {{60, 0}}, {70, 15}, 1));
        QVERIFY(launch(s, "sketch.op.CircularPattern"));
        setNumber(s, "center_x", "50");
        setNumber(s, "center_y", "0");
        setNumber(s, "count", "4");
        QTest::qWait(10);
        QVERIFY(skipItem(s, 2));
        skipItem(s, 2)->setCheckState(Qt::Unchecked);
        QVERIFY(previewApply(s, d, "Circular pattern") > 0);
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        QCOMPARE(countKind(*done, "Line"), 3);
        QVERIFY(hasLine(*done, {50, 5}, {50, 15}));
        QVERIFY(hasLine(*done, {50, -5}, {50, -15}));
        for (auto &e : done->entities)
            if (e.kind == "Line")
                QVERIFY(mm(*done, e.a).x > 40 && mm(*done, e.b).x > 40);
        QCOMPARE(skippedOf(patternRecord(*done)), QList<int>{2});
    }

    // CM-057: a chamfer that loses a relation lists it, and Apply waits for the user.
    void chamferDisclosure() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -10}, {50, 40}));
        auto rows = d.lines({{0, 0}, {40, 0}, {40, 30}});
        QCOMPARE(int(rows.size()), 2);
        QVERIFY(d.relate("Horizontal", {rows[0]}));
        QVERIFY(select(d, {{20, 0}, {40, 15}}, {20, 30}, 2));
        QVERIFY(launch(s, "sketch.op.Chamfer"));
        widget<QComboBox>(s, "sketchEditMethod")->setCurrentText("Equal distance");
        setNumber(s, "distance", "5");
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        QVERIFY(preview(s, delivered, 1));
        auto *disclosure = widget<QListWidget>(s, "lineEditDisclosure");
        auto *consent = widget<QCheckBox>(s, "lineEditConsent");
        auto *apply = widget<QPushButton>(s, "applyLineEdit");
        QCOMPARE(disclosure->count(), 1);
        QVERIFY2(disclosure->item(0)->text().startsWith("Horizontal · Line"),
                 qPrintable(disclosure->item(0)->text()));
        QVERIFY(consent->isVisible() && !consent->isChecked());
        QVERIFY(!apply->isEnabled());
        artifact("cm2b-chamfer-disclosure");
        QTest::mouseClick(consent, Qt::LeftButton, Qt::NoModifier,
                          QPoint(6, consent->height() / 2));
        QVERIFY(consent->isChecked() && apply->isEnabled());
        int before = d.list->count();
        QTest::mouseClick(apply, Qt::LeftButton);
        QVERIFY(d.list->count() > before);
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        QVERIFY(hasLine(*done, {35, 0}, {40, 5}));
        QVERIFY(std::none_of(done->constraints.begin(), done->constraints.end(),
                             [](auto &c) { return c.kind == "Horizontal"; }));
    }

    void keepConstrainedCorner() {
        Drawing d(s);
        QVERIFY(begin(s, d, {50, -10}, {110, 40}));
        QCOMPARE(int(d.lines({{60, 0}, {100, 0}, {100, 30}}).size()), 2);
        QVERIFY(select(d, {{100, 0}}, {75, 25}, 1));
        auto cornerRow = d.list->row(d.list->selectedItems().front());
        auto corner = d.id(cornerRow);
        QVERIFY(d.relate("Fixed", {cornerRow}));
        QVERIFY(select(d, {{100, 0}}, {75, 25}, 1));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        setNumber(s, "radius", "5");
        setCheck(s, "keep_corner", false);
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        QVERIFY(preview(s, delivered, 1));
        auto *disclosure = widget<QListWidget>(s, "lineEditDisclosure");
        QCOMPARE(disclosure->count(), 1);
        QVERIFY(disclosure->item(0)->text().startsWith("Fixed"));
        // Keep constrained corners: nothing is lost.
        setCheck(s, "keep_corner", true);
        QVERIFY(!widget<QPushButton>(s, "applyLineEdit")->isEnabled());
        QVERIFY(preview(s, delivered, 2));
        QCOMPARE(disclosure->count(), 0);
        QVERIFY(widget<QPushButton>(s, "applyLineEdit")->isEnabled());
        QTest::mouseClick(widget<QPushButton>(s, "applyLineEdit"), Qt::LeftButton);
        artifact("cm2b-fillet-kept-corner");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        auto &sharp = done->entity(corner);
        QVERIFY(sharp.construction);
        QCOMPARE(mm(*done, corner).x, 100.0);
        QVERIFY(std::any_of(done->constraints.begin(), done->constraints.end(),
                            [&](auto &c) { return c.kind == "Fixed" && c.a == corner; }));
        QVERIFY(std::any_of(done->constraints.begin(), done->constraints.end(),
                            [&](auto &c) { return c.kind == "Intersection" && c.a == corner; }));
        QCOMPARE(countKind(*done, "Arc"), 1);
        QVERIFY(hasLine(*done, {60, 0}, {95, 0}));
        QVERIFY(hasLine(*done, {100, 5}, {100, 30}));
    }

    void filletCases() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -10}, {170, 75}));
        // Several corners, one radius.
        QCOMPARE(int(d.lines({{0, 40}, {40, 40}, {40, 70}, {0, 70}, {0, 40}}).size()), 4);
        QVERIFY(select(d, {{40, 40}, {40, 70}}, {20, 20}, 2));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        setNumber(s, "radius", "4");
        setCheck(s, "keep_corner", false);
        QVERIFY(previewApply(s, d, "Fillet") > 0);
        // Line/arc: the line and the 3 point arc that starts at its end.
        QCOMPARE(int(d.lines({{60, 40}, {80, 40}}).size()), 1);
        QVERIFY(d.arc({80, 40}, {90, 50}, {83, 47}) >= 0);
        QVERIFY(select(d, {{70, 40}, {83, 47}}, {20, 20}, 2));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        setNumber(s, "radius", "2");
        QVERIFY(previewApply(s, d, "Fillet") > 0);
        // Arc/arc.
        QVERIFY(d.arc({140, 40}, {150, 50}, {143, 47}) >= 0);
        QVERIFY(d.arc({150, 50}, {160, 60}, {153, 57}) >= 0);
        QVERIFY(select(d, {{143, 47}, {153, 57}}, {20, 20}, 2));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        setNumber(s, "radius", "2");
        QVERIFY(previewApply(s, d, "Fillet") > 0);
        // Spline/line: a spline through four clicks, then a line from its end.
        int from = d.list->count();
        d.pick("Spline");
        for (sketch::Vec2 p : {sketch::Vec2{100, 0}, {105, 8}, {115, 8}, {120, 0}})
            QVERIFY(d.click(p));
        widget<QPushButton>(s, "completeSketchSpline")->click();
        QVERIFY(s.idle());
        QCOMPARE(int(d.rows(from, "Spline").size()), 1);
        QCOMPARE(int(d.lines({{120, 0}, {130, 0}}).size()), 1);
        // The corner the spline and the line share.
        QVERIFY(select(d, {{120, 0}}, {20, 20}, 1));
        QVERIFY(launch(s, "sketch.op.Fillet"));
        setNumber(s, "radius", "2");
        QVERIFY(previewApply(s, d, "Fillet") > 0);
        artifact("cm2b-fillet-cases");
        auto done = d.finish();
        QVERIFY(done);
        finished.push_back(done->id);
        QStringList arcs;
        for (auto &e : done->entities)
            if (e.kind == "Arc" && std::abs(e.radius - .004) < 1e-9)
                arcs.append(e.id);
        QCOMPARE(arcs.size(), 2);
        QVERIFY(std::any_of(done->constraints.begin(), done->constraints.end(), [&](auto &c) {
            return c.kind == "Equal" && arcs.contains(c.a) && arcs.contains(c.b);
        }));
        int small = 0;
        for (auto &e : done->entities)
            small += e.kind == "Arc" && std::abs(e.radius - .002) < 1e-9;
        QCOMPARE(small, 3);
        int fillets = 0;
        for (auto value : done->edits)
            fillets += value.toMap().value("mode") == "Fillet";
        QCOMPARE(fillets, 5);
    }

    // Offset Entities on converted geometry: the outer loop of a model face, then one edge.
    void offsetConverted() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -10}, {50, 40}));
        QCOMPARE(int(d.lines({{0, 0}, {40, 0}, {40, 30}, {0, 30}, {0, 0}}).size()), 4);
        QVERIFY(d.solve(false));
        auto base = d.finish();
        QVERIFY(base);
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, base->id);
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
        QVERIFY(previewAndAccept(s));
        auto box = intents(s).last().toMap().value("id").toString();
        auto converted = convertTopFace(s, box);
        QVERIFY(!converted.isEmpty());
        auto loop = sketchOf(s, converted);
        QCOMPARE(countKind(loop, "Line"), 4);
        // Every converted line's midpoint, in loop order from the one at the bottom.
        std::vector<sketch::Vec2> mids;
        for (auto &e : loop.entities)
            if (e.kind == "Line") {
                auto a = mm(loop, e.a), b = mm(loop, e.b);
                mids.push_back({(a.x + b.x) / 2, (a.y + b.y) / 2});
            }
        std::sort(mids.begin(), mids.end(), [](auto p, auto q) {
            return std::atan2(p.y - 15, p.x - 20) < std::atan2(q.y - 15, q.x - 20);
        });
        QVERIFY(d.edit(converted));
        QVERIFY(d.show({-15, -15}, {55, 45}));
        QVERIFY(select(d, mids, {20, 15}, 4));
        QVERIFY(launch(s, "sketch.op.Offset"));
        setNumber(s, "distance", "5");
        setCheck(s, "bidirectional", false);
        setCheck(s, "make_construction", false);
        int before = d.list->count();
        QVERIFY(previewApply(s, d, "Offset entities") > before);
        artifact("cm2b-offset-converted-face");
        // One converted edge on its own, offset the other way: Select chain cleared.
        QVERIFY(select(d, {mids.front()}, {20, 15}, 1));
        QVERIFY(launch(s, "sketch.op.Offset"));
        setNumber(s, "distance", "3");
        setCheck(s, "select_chain", false);
        setCheck(s, "reverse", true);
        QVERIFY(previewApply(s, d, "Offset entities") > 0);
        setCheck(s, "reverse", false);
        setCheck(s, "select_chain", true);
        auto done = d.finish();
        QVERIFY(done);
        auto out = sketchOf(s, converted);
        QCOMPARE(countKind(out, "Line"), 9);
        auto outward = hasLine(out, {-5, -5}, {45, -5}) && hasLine(out, {45, -5}, {45, 35}) &&
                       hasLine(out, {45, 35}, {-5, 35}) && hasLine(out, {-5, 35}, {-5, -5});
        auto inward = hasLine(out, {5, 5}, {35, 5}) && hasLine(out, {35, 5}, {35, 25}) &&
                      hasLine(out, {35, 25}, {5, 25}) && hasLine(out, {5, 25}, {5, 5});
        QVERIFY(outward || inward);
        // The converted members are unchanged.
        for (auto &e : loop.entities)
            if (e.kind == "Line")
                QVERIFY(hasLine(out, mm(loop, e.a), mm(loop, e.b)));
    }

    void saveReopenAndEditAgain() {
        auto path = s.files.filePath("cm2b-engine-gaps.cadproj");
        auto saved = sketch::encode(sketch::parse(s.document().value("sketches").toArray()));
        s.client->saveProject(path, true);
        QTest::qWait(20);
        QVERIFY(wait([&] { return !s.client->outstanding(); }, 60000));
        s.client->closeProject();
        QVERIFY(s.idle());
        s.client->openProject(path);
        QVERIFY(
            wait([&] { return s.client->state().projectOpen && !s.client->outstanding(); }, 60000));
        QCOMPARE(sketch::encode(sketch::parse(s.document().value("sketches").toArray())), saved);
        // The pattern's definition came back with it: reopen and shrink it.
        Drawing d(s);
        QVERIFY(d.edit(patternSketch));
        QVERIFY(d.show({-10, -20}, {60, 20}));
        QVERIFY(select(d, {{48, 3}}, {25, 15}, 1));
        QVERIFY(launch(s, "sketch.op.EditPattern"));
        QVERIFY(wait([&] { return widget<QGroupBox>(s, "lineEditProperties")->isVisible(); }));
        QCOMPARE(widget<QLineEdit>(s, "sketchEdit_count1")->text(), QString("5"));
        QCOMPARE(widget<QLineEdit>(s, "sketchEdit_spacing1")->text(), QString("12"));
        setNumber(s, "count1", "3");
        auto *apply = widget<QPushButton>(s, "applyLineEdit");
        QSignalSpy delivered(s.client, &Client::sketchEditPreview);
        QVERIFY(preview(s, delivered, 1));
        QVERIFY(apply->isEnabled());
        QTest::mouseClick(apply, Qt::LeftButton);
        s.window->command("sketch.finish")->trigger();
        QVERIFY(wait([&] { return !d.panel->active() && !s.client->outstanding(); }));
        auto shrunk = sketchOf(s, patternSketch);
        QCOMPARE(countKind(shrunk, "Circle"), 2);
        QVERIFY(hasCircleAt(shrunk, {0, 0}) && hasCircleAt(shrunk, {12, 0}));
    }
};

int main(int argc, char **argv) {
    return run<EngineGapsNative>(argc, argv);
}

#include "engine_gaps_native.moc"
