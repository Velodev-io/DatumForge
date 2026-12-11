// CM5 native test support, shared by the feature workflow contracts
// (workflow_contracts_cm5.cpp) and the drawn course models (drawn_courses_cm5.cpp): the
// disposable worker session, the FeaturePanel helpers and native sketch authoring.
#pragma once
#include "../support/modal.hpp"
#include "CourseT5.hpp"
#include "CourseT6.hpp"
#include "FeaturePanel.hpp"
#include "MainWindow.hpp"
#include "ModelingFixture.hpp"
#include "SketchPanel.hpp"
#include "SupportEditor.hpp"
#include "features/ModelingIntent.hpp"
#include "model/SupportEditing.hpp"
#include "render/Viewport.hpp"
#include "sketch/Curves.hpp"
#include <QDialogButtonBox>
#include <QFile>
#include <QMouseEvent>
#include <QSettings>
#include <QSignalSpy>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QtTest>
#include <numbers>

namespace cm5_native {
using namespace cad;

inline bool wait(std::function<bool()> ready, qint64 limitMs = 15000) {
    QElapsedTimer timer;
    timer.start();
    while (!ready() && timer.elapsed() < limitMs)
        QTest::qWait(5);
    return ready();
}

inline void checkNear(double actual, double expected, double tolerance) {
    QVERIFY2(std::abs(actual - expected) <= tolerance,
             qPrintable(QString("Expected %1, got %2 (diff %3 > %4)")
                            .arg(expected, 0, 'g', 12)
                            .arg(actual, 0, 'g', 12)
                            .arg(std::abs(actual - expected), 0, 'g', 12)
                            .arg(tolerance, 0, 'g', 12)));
}

inline model::SupportDefinition base(const std::vector<sketch::Sketch> &sketches) {
    model::SupportDefinition d;
    d.document = "Self";
    d.sketches = sketch::encode(sketches);
    for (auto &s : sketches)
        d.history.append(s.id);
    return d;
}

struct SessionCM5 {
    QTemporaryDir root{QDir::tempPath() + "/cad-module5-cm5-workflows-XXXXXX"};
    QTemporaryDir files{QDir::tempPath() + "/cad-module5-cm5-workflow-files-XXXXXX"};
    std::unique_ptr<MainWindow> window;
    Client *client = nullptr;

    bool start(QString units = "mm", double dpr = 1.0) {
        for (auto *dir : {&root, &files}) {
            if (!dir->isValid())
                return false;
            QFile marker(dir->filePath(".cad-test-root"));
            if (!marker.open(QIODevice::WriteOnly))
                return false;
            marker.write("disposable\n");
            marker.close();
        }
        QSettings settings(root.filePath("settings.ini"), QSettings::IniFormat);
        settings.setValue("startup/offerRecovery", false);
        settings.sync();
        window = std::make_unique<MainWindow>(root.filePath("settings.ini"), nullptr, root.path());
        window->resize(1400, 900);
        window->show();
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST")) {
            bool ok = false;
            double expected = qEnvironmentVariable("CAD_EXPECTED_DPR").toDouble(&ok);
            if (!ok || std::abs(window->devicePixelRatioF() - expected) > .01)
                return false;
        }
        client = window->workerClient();
        if (!wait([&] { return client && client->ready(); }))
            return false;
        qWarning() << "Before newProject: ready=" << client->ready()
                   << " outstanding=" << client->outstanding();
        client->newProject("Part", "CM5 native workflows", units);
        qWarning() << "After newProject: outstanding=" << client->outstanding()
                   << " phase=" << int(client->state().phase);
        bool ok = wait([&] {
            return client && client->state().projectOpen &&
                   !client->state().activeDocument.isEmpty() && !client->outstanding();
        });
        qWarning() << "Wait result=" << ok
                   << " projectOpen=" << (client ? client->state().projectOpen : false)
                   << " activeDoc=" << (client ? client->state().activeDocument : QString())
                   << " message=" << (client ? client->state().message : QString());
        return ok;
    }

    bool idle() {
        QTest::qWait(20);
        return wait([&] { return client && !client->outstanding(); });
    }

    QCborMap document() const {
        for (auto value : client->state().documentRecords) {
            auto d = value.toMap();
            if (d.value("id") == client->state().activeDocument)
                return d;
        }
        return {};
    }

    double volume() const {
        auto *panel = window->findChild<FeaturePanel *>();
        if (!panel)
            return 0;
        return panel->latestResult()
            .value("part_measurement")
            .toMap()
            .value("volume_m3")
            .toDouble();
    }
};

// CM5.e.2 course replay helpers. The course sketches are seeded through SetSketches and
// SetModelSupports (seeded workflows): authoring these profiles through the sketch tools is a
// separate dependency. Every feature is then built through the FeaturePanel fields, viewport
// handles, contour dialog and Accept, and the exact result comes from a fresh worker
// MeasurePart request.
inline QCborMap measurement(SessionCM5 &s) {
    if (!s.client)
        return {};
    QSignalSpy spy(s.client, &Client::partResult);
    s.client->projectCommand("MeasurePart", sketch::fields({{"body", QString()},
                                                            {"token", QString()},
                                                            {"second_token", QString()},
                                                            {"density_kg_m3", 0.}}));
    if (!s.idle())
        return {};
    for (auto &arguments : spy) {
        auto m = arguments[0].value<QCborMap>().value("part_measurement").toMap();
        if (m.contains(QStringLiteral("volume_m3")))
            return m;
    }
    return {};
}
inline double measuredVolume(SessionCM5 &s) {
    auto m = measurement(s);
    return m.contains(QStringLiteral("volume_m3")) ? m.value("volume_m3").toDouble() : -1;
}
inline QCborArray intents(SessionCM5 &s) {
    return s.document().value("modeling").toMap().value("intents").toArray();
}
inline void seed(SessionCM5 &s, const std::vector<sketch::Sketch> &sketches) {
    if (!s.client) {
        QFAIL("No worker client");
        return;
    }
    s.client->projectCommand("SetSketches",
                             sketch::fields({{"sketches", sketch::encode(sketches)}}));
    QVERIFY(s.idle());
    s.client->projectCommand("SetModelSupports", sketch::fields({{"model", base(sketches).map()}}));
    QVERIFY(s.idle());
}
template <class W> W *widget(SessionCM5 &s, const char *name) {
    auto *w = s.window->findChild<W *>(QString::fromLatin1(name));
    if (!w)
        qWarning() << "Missing widget" << name;
    return w;
}
inline void chooseProfile(SessionCM5 &s, const QString &sketchId) {
    auto *profile = widget<QComboBox>(s, "featureProfile");
    profile->setCurrentIndex(profile->findData(sketchId));
}
inline bool previewAndAccept(SessionCM5 &s) {
    if (!s.client)
        return false;
    auto *panel = s.window->findChild<FeaturePanel *>();
    panel->preview();
    // An earlier handle-driven preview may already have enabled Accept; wait for this one.
    if (!s.idle() ||
        !wait([&] { return widget<QPushButton>(s, "acceptFeatureButton")->isEnabled(); })) {
        qWarning() << "Preview refused:" << s.client->state().message << "/"
                   << widget<QLabel>(s, "featureDiagnostic")->text();
        return false;
    }
    panel->finish();
    if (!s.idle() || panel->active()) {
        qWarning() << "Accept did not complete:" << s.client->state().message << "/"
                   << widget<QLabel>(s, "featureDiagnostic")->text();
        return false;
    }
    return true;
}
struct Use {
    QString entity;
    double from = 0, to = 1;
    bool reverse = false;
};
// Fills the contour dialog: each region is its outer boundary, then holes; curves in
// traversal order with their parameter interval and direction.
inline bool chooseContours(SessionCM5 &s,
                           const std::vector<std::vector<std::vector<Use>>> &regions) {
    widget<QComboBox>(s, "featureProfileMode")->setCurrentText("SelectedRegions");
    bool filled = false;
    QTimer::singleShot(0, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog || dialog->objectName() != "featureContourDialog")
            return;
        auto *curves = dialog->findChild<QComboBox *>("featureContourCurve");
        QDoubleSpinBox *from = nullptr, *to = nullptr;
        for (auto *spin : dialog->findChildren<QDoubleSpinBox *>())
            (spin->prefix() == "From " ? from : to) = spin;
        QCheckBox *reverse = nullptr;
        for (auto *check : dialog->findChildren<QCheckBox *>())
            if (check->text() == "Reverse traversal")
                reverse = check;
        if (!curves || !from || !to || !reverse)
            return;
        for (auto &region : regions)
            for (size_t b = 0; b < region.size(); ++b) {
                dialog
                    ->findChild<QPushButton *>(b == 0 ? "featureContourAddRegion"
                                                      : "featureContourAddHole")
                    ->click();
                for (auto &use : region[b]) {
                    curves->setCurrentIndex(curves->findData(use.entity));
                    from->setValue(0);
                    to->setValue(use.to);
                    from->setValue(use.from);
                    reverse->setChecked(use.reverse);
                    dialog->findChild<QPushButton *>("featureContourAddCurve")->click();
                }
            }
        filled = true;
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    widget<QPushButton>(s, "featureSelectRegions")->click();
    return filled;
}
// Undo and redo the last accepted transaction: the intents and the exact volume step back to
// `before` and forward to `after`.
inline void undoRedo(SessionCM5 &s, double before, double after, double tolerance) {
    if (!s.client) {
        QFAIL("No worker client");
        return;
    }
    auto count = intents(s).size();
    s.window->command("undo")->trigger();
    QVERIFY(s.idle());
    QCOMPARE(intents(s).size(), count - 1);
    if (before > 0)
        checkNear(measuredVolume(s), before, tolerance);
    s.window->command("redo")->trigger();
    QVERIFY(s.idle());
    QCOMPARE(intents(s).size(), count);
    checkNear(measuredVolume(s), after, tolerance);
}
// Save, close and reopen: the saved intents come back unchanged and rebuild the same solid.
inline void saveReopen(SessionCM5 &s, const QString &name, double volume, double tolerance) {
    if (!s.client) {
        QFAIL("No worker client");
        return;
    }
    auto saved = intents(s);
    auto path = s.files.filePath(name + ".cadproj");
    // Save and reopen are slow for the drawn T5 Tutorial 1: about 11 s and 13 s in the debug
    // build on the available Mac, and longer on the hosted runners. Both get 60 s.
    s.client->saveProject(path, true);
    QTest::qWait(20);
    QVERIFY(wait([&] { return s.client && !s.client->outstanding(); }, 60000));
    s.client->closeProject();
    QVERIFY(s.idle());
    s.client->openProject(path);
    QVERIFY(wait([&] { return s.client->state().projectOpen && !s.client->outstanding(); }, 60000));
    QCOMPARE(intents(s), saved);
    checkNear(measuredVolume(s), volume, tolerance);
}
inline double degrees(double radians) {
    return radians * 180 / std::numbers::pi;
}

// CM5.e native sketch authoring. A course sketch is drawn with pointer clicks on the sketch
// canvas, deliberately off its dimensions, and then driven to the course values with the
// PropertyManager's relations and dimensions and the worker's solve. Nothing is seeded.
struct Drawing {
    SessionCM5 &s;
    SketchPanel *panel = nullptr;
    SketchView *canvas = nullptr;
    QListWidget *list = nullptr;
    explicit Drawing(SessionCM5 &session) : s(session) {
        panel = s.window->findChild<SketchPanel *>();
        canvas = panel->canvas();
        list = widget<QListWidget>(s, "sketchEntities");
    }
    // Insert > Sketch on a principal plane ("XY" Front, "XZ" Top, "YZ" Right).
    bool begin(const QString &plane = "XY") {
        panel->choosePlane(plane);
        s.window->command("sketch")->trigger();
        return wait([&] { return panel->active() && canvas->isVisible(); });
    }
    // Rows of the entity list created since `from`, of one kind ("Point", "Line", ...).
    std::vector<int> rows(int from, const QString &kind) const {
        std::vector<int> found;
        for (int i = from; i < list->count(); ++i)
            if (list->item(i)->text().startsWith(kind + " "))
                found.push_back(i);
        return found;
    }
    // The sketch origin: a typed construction point, fixed. Returns its row.
    int origin() {
        int row = list->count();
        widget<QComboBox>(s, "sketchTool")->setCurrentText("Point");
        widget<QCheckBox>(s, "sketchConstruction")->setChecked(true);
        widget<QLineEdit>(s, "sketchX")->setText("0");
        widget<QLineEdit>(s, "sketchY")->setText("0");
        widget<QPushButton>(s, "addSketchCoordinate")->click();
        widget<QCheckBox>(s, "sketchConstruction")->setChecked(false);
        return relate("Fixed", {row}) ? row : -1;
    }
    // Zooms out with the mouse wheel over the canvas centre until the rectangle from `low`
    // to `high` (millimetres) is on screen with a margin.
    bool show(sketch::Vec2 low, sketch::Vec2 high) {
        auto margin = canvas->rect().adjusted(40, 40, -40, -40);
        auto visible = [&] {
            return margin.contains(canvas->screen({low.x * 1e-3, low.y * 1e-3}).toPoint()) &&
                   margin.contains(canvas->screen({high.x * 1e-3, high.y * 1e-3}).toPoint());
        };
        QPointF centre = canvas->rect().center();
        for (int i = 0; i < 40 && !visible(); ++i) {
            QWheelEvent wheel(centre, canvas->mapToGlobal(centre), {}, QPoint(0, -120),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(canvas, &wheel);
        }
        return visible();
    }
    bool click(sketch::Vec2 mm) {
        auto at = canvas->screen({mm.x * 1e-3, mm.y * 1e-3}).toPoint();
        if (!canvas->rect().contains(at)) {
            qWarning() << "Click outside the canvas" << mm.x << mm.y << at << canvas->size();
            return false;
        }
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, at);
        return s.idle();
    }
    // A chain of lines through the clicked points (millimetres). Clicking the first point
    // again closes it. Returns the rows of the lines, in drawing order.
    std::vector<int> lines(const std::vector<sketch::Vec2> &points, bool construction = false) {
        int from = list->count();
        pick("Line");
        widget<QCheckBox>(s, "sketchConstruction")->setChecked(construction);
        for (auto p : points)
            if (!click(p))
                return {};
        panel->endChain();
        widget<QCheckBox>(s, "sketchConstruction")->setChecked(false);
        s.idle();
        return rows(from, "Line");
    }
    // Picks a sketch tool from the CommandManager. The tool buttons toggle, so one that is
    // already active is left alone.
    void pick(const QString &tool) {
        auto *action = s.window->command("sketch.tool." + tool);
        if (!action->isChecked())
            action->trigger();
    }
    // The entity id behind a list row.
    QString id(int row) const {
        return list->item(row)->data(Qt::UserRole).toString();
    }
    // Circle tool: a click for the centre and one on the rim (millimetres). Returns its row.
    int circle(sketch::Vec2 centre, sketch::Vec2 rim) {
        int from = list->count();
        pick("Circle");
        if (!click(centre) || !click(rim))
            return -1;
        auto found = rows(from, "Circle");
        return found.size() == 1 ? found[0] : -1;
    }
    // 3 Point Arc tool: clicks for the two ends, then one the arc passes through. An end
    // clicked on an existing point is joined to it. Returns the arc's row.
    int arc(sketch::Vec2 start, sketch::Vec2 end, sketch::Vec2 through) {
        int from = list->count();
        pick("3 Point Arc");
        if (!click(start) || !click(end) || !click(through))
            return -1;
        auto found = rows(from, "Arc");
        return found.size() == 1 ? found[0] : -1;
    }
    // Point tool: one construction point at a click. Returns its row.
    int guidePoint(sketch::Vec2 at) {
        int row = list->count();
        pick("Point");
        widget<QCheckBox>(s, "sketchConstruction")->setChecked(true);
        bool placed = click(at);
        widget<QCheckBox>(s, "sketchConstruction")->setChecked(false);
        return placed && list->count() == row + 1 ? row : -1;
    }
    // A pointer move over the canvas with no button held, sent to it directly.
    // QTest::mouseMove did not reach the canvas before the next click on Cocoa.
    void hover(sketch::Vec2 mm) {
        QPointF at = canvas->screen({mm.x * 1e-3, mm.y * 1e-3});
        QMouseEvent move(QEvent::MouseMove, at, canvas->mapToGlobal(at), Qt::NoButton, Qt::NoButton,
                         Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
    }
    // Tangent Arc tool: a click on a line or arc end, a move along its direction so the arc
    // leaves it tangent, and a click for the arc's other end. Returns the arc's row.
    //
    // The tool takes tangent or normal from the first pointer move away from the end, and
    // returning to the end clears that choice. The pointer is brought back to the end
    // first, so a move the system pointer delivered meanwhile does not decide it.
    int tangentArc(sketch::Vec2 from, sketch::Vec2 along, sketch::Vec2 to) {
        int first = list->count();
        pick("Tangent Arc");
        if (!click(from))
            return -1;
        hover(from);
        hover(along);
        if (!click(to))
            return -1;
        auto found = rows(first, "Arc");
        return found.size() == 1 ? found[0] : -1;
    }
    // Edit Sketch on an accepted sketch, for one the support editor created.
    bool edit(const QString &sketch) {
        panel->chooseSketch(sketch);
        s.window->command("sketch.edit")->trigger();
        return wait([&] { return panel->active() && canvas->isVisible(); });
    }
    // Selects rows of the entity list and adds a relation, or a dimension with its value.
    bool relate(const QString &kind, const std::vector<int> &selected,
                const QString &expression = {}) {
        pick("Select / drag");
        list->clearSelection();
        for (int row : selected)
            list->item(row)->setSelected(true);
        auto *relation = widget<QComboBox>(s, "sketchRelation");
        relation->setCurrentText(kind);
        if (!expression.isEmpty())
            widget<QLineEdit>(s, "sketchDimension")->setText(expression);
        auto *add = widget<QPushButton>(s, "addSketchConstraint");
        if (relation->currentText() != kind || !add->isEnabled()) {
            qWarning() << "Relation refused:" << kind << selected
                       << relation->itemData(relation->currentIndex(), Qt::ToolTipRole).toString();
            return false;
        }
        int before = widget<QListWidget>(s, "sketchConstraints")->count();
        add->click();
        return widget<QListWidget>(s, "sketchConstraints")->count() > before;
    }
    // Smart Dimension: selects the entities, places the dimension with a click and sets its
    // kind and value in the Modify dialog, which previews through the worker before Apply.
    bool dimension(const QString &mode, const std::vector<int> &selected,
                   const QString &expression) {
        pick("Select / drag");
        list->clearSelection();
        for (int row : selected)
            list->item(row)->setSelected(true);
        if (!panel->dimensionAvailable()) {
            qWarning() << "Smart Dimension is not available for" << selected;
            return false;
        }
        bool applied = false;
        auto modal = test::whenModal(s.window.get(), [&](QDialog *d) {
            auto *modes = d->findChild<QComboBox *>("dimensionMode");
            auto *apply = d->findChild<QPushButton *>("dimensionApply");
            int index = modes ? modes->findData(mode) : -1;
            if (index < 0 || !apply) {
                qWarning() << "Dimension kind not offered:" << mode;
                d->reject();
                return;
            }
            modes->setCurrentIndex(index);
            d->findChild<QLineEdit *>("dimensionExpression")->setText(expression);
            d->findChild<QPushButton *>("dimensionPreview")->click();
            if (!wait([&] { return apply->isEnabled(); })) {
                qWarning() << "Dimension refused:" << mode << expression
                           << d->findChild<QLabel *>("dimensionStatus")->text();
                d->reject();
                return;
            }
            apply->click();
            applied = true;
        });
        s.window->command("sketch.dimension")->trigger();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(canvas->width() - 30, 70));
        return s.idle() && applied;
    }
    // Solve preview. A plain sketch must come back fully defined. A sketch in a model that
    // already has features or supports is rebuilt with them, and that preview reports no
    // degrees of freedom: its definition and geometry are checked after Finish instead.
    bool solve(bool reportsDefinition = true) {
        widget<QPushButton>(s, "previewSketchButton")->click();
        if (!s.idle())
            return false;
        auto state = s.client->state();
        if (state.phase != Phase::PreviewReady ||
            (reportsDefinition && !state.message.startsWith("FullyDefined"))) {
            qWarning() << "Sketch solve:" << int(state.phase) << state.message
                       << widget<QLabel>(s, "sketchContext")->text();

            return false;
        }
        return true;
    }
    // Finish Sketch. Returns the accepted sketch, the last in the document.
    std::optional<sketch::Sketch> finish() {
        auto revision = s.client->state().revision;
        s.window->command("sketch.finish")->trigger();
        if (!wait([&] { return !panel->active() && !s.client->outstanding(); }) ||
            s.client->state().revision != revision + 1) {
            qWarning() << "Finish Sketch:" << s.client->state().message;
            return {};
        }
        auto all = sketch::parse(s.document().value("sketches").toArray());
        if (all.empty())
            return {};
        return all.back();
    }
};
// An upstream edit through the desktop: Edit Sketch on an accepted sketch, a double-click on
// one of its dimension labels, the new value in the Modify dialog (previewed, then applied)
// and Finish Sketch. True when the edit is accepted as one new revision. A caller's earlier
// test::whenModal that never fired must be released first, or it takes this dialog.
inline bool changeDimension(SessionCM5 &s, Drawing &d, const QString &sketch,
                            const QString &dimension, const QString &expression) {
    if (!d.edit(sketch))
        return false;
    d.pick("Select / drag");
    d.canvas->repaint();
    // The label is where the last paint put it. Wait until two paints agree, so a view that
    // is still settling after Edit Sketch does not move it under the pointer.
    QRectF label;
    if (!wait([&] {
            QTest::qWait(20);
            d.canvas->repaint();
            auto now = d.canvas->dimensionLabelRect(dimension);
            bool settled = !now.isEmpty() && now == label;
            label = now;
            return settled;
        })) {
        qWarning() << "Dimension label not drawn:" << dimension << label;
        return false;
    }
    bool applied = false, opened = false;
    auto modal = test::whenModal(s.window.get(), [&](QDialog *dialog) {
        opened = true;
        dialog->findChild<QLineEdit *>("dimensionExpression")->setText(expression);
        dialog->findChild<QPushButton *>("dimensionPreview")->click();
        auto *apply = dialog->findChild<QPushButton *>("dimensionApply");
        if (!wait([&] { return apply->isEnabled(); })) {
            qWarning() << "Modify refused:" << expression
                       << dialog->findChild<QLabel *>("dimensionStatus")->text();
            dialog->reject();
            return;
        }
        apply->click();
        applied = true;
    });
    QTest::mouseDClick(d.canvas, Qt::LeftButton, Qt::NoModifier,
                       d.canvas->dimensionLabelRect(dimension).center().toPoint());
    if (!s.idle() || !applied) {
        qWarning() << "Modify not applied: opened" << opened << "label"
                   << d.canvas->dimensionLabelRect(dimension)
                   << widget<QLabel>(s, "sketchContext")->text();
        return false;
    }
    auto revision = s.client->state().revision;
    s.window->command("sketch.finish")->trigger();
    if (!wait([&] { return !d.panel->active() && !s.client->outstanding(); }) ||
        s.client->state().revision != revision + 1) {
        qWarning() << "Upstream edit not accepted:" << s.client->state().message;
        return false;
    }
    return true;
}
// The accepted sketch has no freedom left: its relations and dimensions fix every point,
// radius and arc end. The worker solves it alone, for a sketch whose own preview went
// through the model rebuild and so reported no status.
inline bool fullyDefined(SessionCM5 &s, const sketch::Sketch &drawn) {
    s.client->projectCommand("PreviewSketches",
                             sketch::fields({{"sketches", sketch::encode({drawn})}}));
    if (!s.idle() || !s.client->state().message.startsWith("FullyDefined · DOF 0")) {
        qWarning() << "Sketch definition:" << int(s.client->state().phase)
                   << s.client->state().message;
        return false;
    }
    return true;
}
// The drawn sketch's non-construction points are the given course points (mm), as sets.
inline bool hasPoints(const sketch::Sketch &drawn, const std::vector<sketch::Vec2> &course,
                      double toleranceMm) {
    std::vector<sketch::Vec2> a;
    for (auto &e : drawn.entities)
        if (e.kind == "Point" && !e.construction)
            a.push_back({e.point.x * 1e3, e.point.y * 1e3});
    if (a.size() != course.size()) {
        qWarning() << "Point counts differ:" << a.size() << course.size();
        return false;
    }
    for (auto &p : a)
        if (std::none_of(course.begin(), course.end(),
                         [&](auto &q) { return sketch::length(p, q) <= toleranceMm; })) {
            qWarning() << "No course point at" << QString::number(p.x, 'g', 15)
                       << QString::number(p.y, 'g', 15);
            return false;
        }
    return true;
}
// The drawn sketch's non-construction points equal the course builder's, as sets (metres).
inline bool samePoints(const sketch::Sketch &drawn, const sketch::Sketch &course,
                       double tolerance) {
    std::vector<sketch::Vec2> a, b;
    for (auto &e : drawn.entities)
        if (e.kind == "Point" && !e.construction)
            a.push_back(e.point);
    for (auto &e : course.entities)
        if (e.kind == "Point" && !e.construction)
            b.push_back(e.point);
    if (a.size() != b.size()) {
        qWarning() << "Point counts differ:" << a.size() << b.size();
        return false;
    }
    for (auto &p : a)
        if (std::none_of(b.begin(), b.end(),
                         [&](auto &q) { return sketch::length(p, q) <= tolerance; })) {
            qWarning() << "No course point at" << QString::number(p.x * 1e3, 'g', 15)
                       << QString::number(p.y * 1e3, 'g', 15);
            return false;
        }
    return true;
}
// One QApplication with the 3D view's surface format, then the test object.
template <class Tests> int run(int argc, char **argv) {
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    Tests tests;
    return QTest::qExec(&tests, argc, argv);
}
} // namespace cm5_native
