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

using namespace cad;

namespace {
bool wait(std::function<bool()> ready) {
    QElapsedTimer timer;
    timer.start();
    while (!ready() && timer.elapsed() < 15000)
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
QCborMap measurement(SessionCM5 &s) {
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
double measuredVolume(SessionCM5 &s) {
    auto m = measurement(s);
    return m.contains(QStringLiteral("volume_m3")) ? m.value("volume_m3").toDouble() : -1;
}
QCborArray intents(SessionCM5 &s) {
    return s.document().value("modeling").toMap().value("intents").toArray();
}
void seed(SessionCM5 &s, const std::vector<sketch::Sketch> &sketches) {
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
void chooseProfile(SessionCM5 &s, const QString &sketchId) {
    auto *profile = widget<QComboBox>(s, "featureProfile");
    profile->setCurrentIndex(profile->findData(sketchId));
}
bool previewAndAccept(SessionCM5 &s) {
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
bool chooseContours(SessionCM5 &s, const std::vector<std::vector<std::vector<Use>>> &regions) {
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
void undoRedo(SessionCM5 &s, double before, double after, double tolerance) {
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
void saveReopen(SessionCM5 &s, const QString &name, double volume, double tolerance) {
    if (!s.client) {
        QFAIL("No worker client");
        return;
    }
    auto saved = intents(s);
    auto path = s.files.filePath(name + ".cadproj");
    s.client->saveProject(path, true);
    QVERIFY(s.idle());
    s.client->closeProject();
    QVERIFY(s.idle());
    s.client->openProject(path);
    QVERIFY(wait([&] { return s.client->state().projectOpen && !s.client->outstanding(); }));
    QCOMPARE(intents(s), saved);
    checkNear(measuredVolume(s), volume, tolerance);
}
double degrees(double radians) {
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
    // Tangent Arc tool: a click on a line or arc end, a move along its direction so the arc
    // leaves it tangent, and a click for the arc's other end. Returns the arc's row.
    int tangentArc(sketch::Vec2 from, sketch::Vec2 along, sketch::Vec2 to) {
        int first = list->count();
        pick("Tangent Arc");
        if (!click(from))
            return -1;
        QTest::mouseMove(canvas, canvas->screen({along.x * 1e-3, along.y * 1e-3}).toPoint());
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
// The accepted sketch has no freedom left: its relations and dimensions fix every point,
// radius and arc end. The worker solves it alone, for a sketch whose own preview went
// through the model rebuild and so reported no status.
bool fullyDefined(SessionCM5 &s, const sketch::Sketch &drawn) {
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
bool hasPoints(const sketch::Sketch &drawn, const std::vector<sketch::Vec2> &course,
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
bool samePoints(const sketch::Sketch &drawn, const sketch::Sketch &course, double tolerance) {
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
} // namespace

class WorkflowContractsCM5 : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }

    void savedParametersAndPointerRegression() {
        Client client;
        sketch::Sketch sketch;
        sketch.rectangle({0, 0}, {.03, .02});
        auto intent = modeling_fixture::extrude(sketch.id);
        auto direction = modeling_fixture::blind();
        direction.remove(QStringLiteral("value"));
        direction.insert(QStringLiteral("mode"), "OffsetFromSurface");
        direction.insert(QStringLiteral("reference"),
                         support_fixture::ref(sketch.id, "Plane").map());
        direction.insert(QStringLiteral("offset"), .003);
        direction.insert(QStringLiteral("offset_reverse"), true);
        intent.insert(QStringLiteral("direction1"), direction);
        auto doc =
            sketch::fields({{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                            {"units", "mm"},
                            {"sketches", sketch::encode({sketch})},
                            {"features", QCborArray{}},
                            {"model_supports", modeling_fixture::base({sketch}).map()},
                            {"modeling", sketch::fields({{"intents", QCborArray{intent}}})}});
        FeaturePanel panel(&client);
        panel.install(doc, true);
        panel.begin({}, intent.value("id").toString());
        QCOMPARE(panel.findChild<QDoubleSpinBox *>("featureSurfaceOffset")->value(), 3.0);
        QVERIFY(panel.findChild<QCheckBox *>("featureOffsetReverse")->isChecked());
        panel.discard();
        auto largeOffset = intent;
        auto largeDirection = direction;
        largeDirection.insert(QStringLiteral("offset"), 3.0);
        largeOffset.insert(QStringLiteral("direction1"), largeDirection);
        doc.insert(QStringLiteral("modeling"),
                   sketch::fields({{"intents", QCborArray{largeOffset}}}));
        panel.install(doc, true);
        panel.begin({}, largeOffset.value("id").toString());
        QCOMPARE(panel.findChild<QDoubleSpinBox *>("featureSurfaceOffset")->value(), 3000.0);
        panel.discard();
        auto second = direction;
        second.insert(QStringLiteral("offset"), .005);
        second.insert(QStringLiteral("offset_reverse"), false);
        intent.insert(QStringLiteral("direction2"), second);
        doc.insert(QStringLiteral("modeling"), sketch::fields({{"intents", QCborArray{intent}}}));
        panel.install(doc, true);
        panel.begin({}, intent.value("id").toString());
        QCOMPARE(panel.findChild<QDoubleSpinBox *>("featureSurfaceOffset2")->value(), 5.0);
        QVERIFY(!panel.findChild<QCheckBox *>("featureOffsetReverse2")->isChecked());
        panel.discard();
        auto revolved = intent;
        revolved.insert(QStringLiteral("kind"), "Revolve");
        revolved.insert(QStringLiteral("direction1"),
                        sketch::fields({{"mode", "Midplane"}, {"value", std::numbers::pi}}));
        revolved.insert(QStringLiteral("direction2"), QCborValue(nullptr));
        auto axis = support_fixture::ref(sketch.id, "Curve", sketch.entities[0].id);
        revolved.insert(QStringLiteral("axis"), axis.map());
        doc.insert(QStringLiteral("modeling"), sketch::fields({{"intents", QCborArray{revolved}}}));
        panel.install(doc, true);
        panel.begin({}, revolved.value("id").toString());
        QCOMPARE(panel.findChild<QComboBox *>("featureRevolveExtent")->currentText(),
                 QString("Midplane"));
        panel.discard();
        auto owner = QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto wanted = support_fixture::ref(owner, "Face");
        wanted.topology = "face/" + QString(64, 'b');
        auto first = wanted;
        first.topology = "face/" + QString(64, 'a');
        intent.insert(QStringLiteral("start"),
                      sketch::fields({{"mode", "Surface"}, {"reference", wanted.map()}}));
        doc.insert(QStringLiteral("modeling"), sketch::fields({{"intents", QCborArray{intent}}}));
        panel.install(doc, true);
        panel.begin({}, intent.value("id").toString());
        client.modelingInputs(sketch::fields({{"bodies", QCborArray{}},
                                              {"references", QCborArray{first.map(), wanted.map()}},
                                              {"sketches", sketch::encode({sketch})}}));
        QCOMPARE(
            panel.findChild<QComboBox *>("featureStartReference")->currentData().value<QCborMap>(),
            wanted.map());
        panel.discard();
        Viewport viewport;
        viewport.resize(640, 480);
        viewport.setDraftManipulator({}, {0, 0, 1}, 10);
        QSignalSpy moved(&viewport, &Viewport::draftManipulatorMoved);
        auto start = viewport.project({});
        QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(&viewport, &press);
        auto end = start + QPointF(10, 0);
        for (int i = 0; i < 2; ++i) {
            QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton, Qt::LeftButton,
                             Qt::NoModifier);
            QApplication::sendEvent(&viewport, &move);
        }
        QCOMPARE(moved.size(), 2);
        QCOMPARE(moved[0][0].toDouble(), moved[1][0].toDouble());
        viewport.setDraftManipulator({}, {0, 1, 0}, 180, 360);
        viewport.dragDraftAngleHandle(10);
        QCOMPARE(moved.last()[0].toDouble(), 190.0);
    }

    void typedInputsAndParameterHandles() {
        SessionCM5 s;
        if (!s.start() || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        sketch::Sketch profile;
        profile.rectangle({0, 0}, {.02, .02});
        s.client->projectCommand("SetSketches",
                                 sketch::fields({{"sketches", sketch::encode({profile})}}));
        QVERIFY(s.idle());
        auto *panel = s.window->findChild<FeaturePanel *>();
        s.window->command("extrude")->trigger();
        QVERIFY(s.idle());
        QVERIFY(panel->isModelingActive());
        auto ready = [&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        };
        panel->preview();
        QVERIFY2(wait(ready),
                 qPrintable(s.client->state().message + " / " +
                            s.window->findChild<QLabel *>("featureDiagnostic")->text()));
        panel->finish();
        QVERIFY(s.idle());
        QVERIFY(!s.window->command("history")->isEnabled());
        panel->begin("LegacyFeature");
        QVERIFY(!panel->active());
        auto revision = s.client->state().revision;
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QCheckBox *>("featureDirection2Enable")->setChecked(true);
        s.window->findChild<QDoubleSpinBox *>("featureDepth2")->setValue(20);
        auto *handles = s.window->findChild<QComboBox *>("featureHandleParameter");
        handles->setCurrentText("Direction 2 depth");
        s.window->sceneView()->dragExtrudeDepthHandle(5);
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureDepth2")->value(), 25.0);
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureDepth")->value(), 10.0);
        QVERIFY(s.idle());
        panel->discard();
        QVERIFY(s.idle());
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QComboBox *>("featureThinMode")->setCurrentText("TwoDirection");
        s.window->findChild<QDoubleSpinBox *>("featureThickness2")->setValue(2);
        handles->setCurrentText("Thickness 2");
        s.window->sceneView()->dragExtrudeDepthHandle(1);
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureThickness2")->value(), 3.0);
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureThickness1")->value(), 1.0);
        QVERIFY(s.idle());
        panel->discard();
        QVERIFY(s.idle());
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QComboBox *>("featureStartMode")->setCurrentText("Vertex");
        auto *start = s.window->findChild<QComboBox *>("featureStartReference");
        for (int i = 0; i < start->count(); ++i)
            if (start->itemData(i).value<QCborMap>().value("role") == "Vertex") {
                start->setCurrentIndex(i);
                break;
            }
        QCOMPARE(start->currentData().value<QCborMap>().value("role").toString(),
                 QString("Vertex"));
        panel->preview();
        QVERIFY2(wait(ready),
                 qPrintable(s.client->state().message + " / " +
                            s.window->findChild<QLabel *>("featureDiagnostic")->text()));
        panel->discard();
        QVERIFY(s.idle());
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QComboBox *>("featureStartMode")->setCurrentText("Offset");
        s.window->findChild<QDoubleSpinBox *>("featureStartOffset")->setValue(-5);
        s.window->findChild<QComboBox *>("featureExtent")->setCurrentText("UpToBody");
        auto *end = s.window->findChild<QComboBox *>("featureDir1Reference");
        QCOMPARE(end->currentData().value<QCborMap>().value("role").toString(), QString("Object"));
        panel->preview();
        QVERIFY2(wait(ready),
                 qPrintable(s.client->state().message + " / " +
                            s.window->findChild<QLabel *>("featureDiagnostic")->text()));
        panel->discard();
        QVERIFY(s.idle());
        QCOMPARE(s.client->state().revision, revision);
    }

    void asymmetricDraftRectangleFixture() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        sketch::Sketch rect;
        rect.name = "Tutorial1Profile";
        rect.rectangle({0, 0}, {.03, .02}); // 30 mm x 20 mm

        s.client->projectCommand("SetSketches",
                                 sketch::fields({{"sketches", sketch::encode({rect})}}));
        QVERIFY(s.idle());

        auto baseModel = base({rect});
        s.client->projectCommand("SetModelSupports", sketch::fields({{"model", baseModel.map()}}));
        QVERIFY(s.idle());

        auto *panel = s.window->findChild<FeaturePanel *>();
        QVERIFY(panel);
        panel->begin("Extrude");
        QVERIFY(s.idle());
        QVERIFY(panel->active());
        QVERIFY(panel->isModelingActive());

        auto *profile = s.window->findChild<QComboBox *>("featureProfile");
        profile->setCurrentIndex(profile->findData(rect.id));

        // Direction 1: 10 mm, draft 35 degrees outward
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(10);
        s.window->findChild<QCheckBox *>("featureDraftEnable")->setChecked(true);
        s.window->findChild<QDoubleSpinBox *>("featureDraftAngle")->setValue(35);
        s.window->findChild<QCheckBox *>("featureDraftOutward")->setChecked(true);

        // Direction 2: 15 mm, draft 0 degrees
        s.window->findChild<QCheckBox *>("featureDirection2Enable")->setChecked(true);
        s.window->findChild<QDoubleSpinBox *>("featureDepth2")->setValue(15);

        // Viewport depth and draft manipulator interaction
        auto *viewport = s.window->sceneView();
        QVERIFY(viewport);
        viewport->dragExtrudeDepthHandle(5.0); // drag handle +5 mm
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureDepth")->value(), 15.0);
        viewport->dragExtrudeDepthHandle(-5.0); // restore to 10 mm
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureDepth")->value(), 10.0);

        s.window->findChild<QComboBox *>("featureHandleParameter")
            ->setCurrentText("Direction 1 draft");
        viewport->dragDraftAngleHandle(5.0); // drag draft handle +5 deg (to 40 deg)
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureDraftAngle")->value(), 40.0);
        viewport->dragDraftAngleHandle(-5.0); // restore to 35 deg
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureDraftAngle")->value(), 35.0);

        // Preview
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        QVERIFY(s.client->mesh());

        // Accept
        panel->finish();
        QVERIFY(s.idle());
        QVERIFY(!panel->active());

        // Check document modeling intents
        auto doc = s.document();
        QVERIFY(doc.contains(QStringLiteral("modeling")));
        auto intents = doc.value("modeling").toMap().value("intents").toArray();
        QCOMPARE(intents.size(), 1);
        auto f1 = intents[0].toMap();
        QCOMPARE(f1.value("kind").toString(), QString("Extrude"));
        QCOMPARE(f1.value("operation").toString(), QString("NewBody"));
        QCOMPARE(f1.value("direction1").toMap().value("value").toDouble(), 0.010);
        QCOMPARE(f1.value("direction2").toMap().value("value").toDouble(), 0.015);
        checkNear(f1.value("direction1").toMap().value("draft").toMap().value("angle").toDouble(),
                  35 * std::numbers::pi / 180.0, 1e-10);
        QVERIFY(f1.value("direction1").toMap().value("draft").toMap().value("outward").toBool());

        // Verify volume matches independent geometry:
        // Dir 1: truncated pyramid from (30x20) to (30+2*10*tan35) x (20+2*10*tan35)
        // Dir 2: rectangular prism 30x20x15 mm³ = 9000 mm³
        double h1 = 0.010, A0 = 0.03 * 0.02;
        double a1 = 0.03 + 2 * h1 * std::tan(35 * std::numbers::pi / 180.0);
        double b1 = 0.02 + 2 * h1 * std::tan(35 * std::numbers::pi / 180.0);
        double A1 = a1 * b1;
        double volDir1 = h1 / 3.0 * (A0 + A1 + std::sqrt(A0 * A1));
        double volDir2 = 0.03 * 0.02 * 0.015;
        double expectedVol = volDir1 + volDir2;
        checkNear(s.volume(), expectedVol, 1e-7);

        // Tree integration: double-click intent to edit
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        QVERIFY(tree);
        auto intentId = f1.value("id").toString();
        panel->begin({}, intentId);
        QVERIFY(s.idle());
        QVERIFY(panel->active());
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureDepth")->value(), 10.0);
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("featureDepth2")->value(), 15.0);
        panel->discard();
        QVERIFY(!panel->active());
    }

    void thinExtrusionRectangleFixture() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        sketch::Sketch rect;
        rect.name = "ThinProfile";
        rect.rectangle({0, 0}, {.04, .02}); // 40 mm x 20 mm

        s.client->projectCommand("SetSketches",
                                 sketch::fields({{"sketches", sketch::encode({rect})}}));
        QVERIFY(s.idle());
        auto baseModel = base({rect});
        s.client->projectCommand("SetModelSupports", sketch::fields({{"model", baseModel.map()}}));
        QVERIFY(s.idle());

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        auto *profile = s.window->findChild<QComboBox *>("featureProfile");
        profile->setCurrentIndex(profile->findData(rect.id));

        // Midplane 20 mm total depth
        s.window->findChild<QComboBox *>("featureExtent")->setCurrentText("Midplane");
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(20);

        // OneDirection inward 3 mm thin extrusion
        s.window->findChild<QComboBox *>("featureThinMode")->setCurrentText("OneDirection");
        s.window->findChild<QDoubleSpinBox *>("featureThickness1")->setValue(3);
        s.window->findChild<QCheckBox *>("featureThinReverse")->setChecked(false); // inward

        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());

        // Inward 3mm wall: outer 40x20, inner (40-6)x(20-6) = 34x14
        // Area = 40*20 - 34*14 = 800 - 476 = 324 mm²
        // Volume = 324 mm² * 20 mm = 6480 mm³ = 6.48e-6 m³
        double expectedVol = (0.04 * 0.02 - 0.034 * 0.014) * 0.02;
        checkNear(s.volume(), expectedVol, 1e-8);
    }

    void t6SelectedContoursAndReuse() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        sketch::Sketch multi;
        multi.name = "MultiRegion";
        multi.rectangle({0, 0}, {.04, .03}); // 40x30 outer
        auto center = multi.point({.02, .015});
        multi.circle(center, .005); // R=5 mm hole

        s.client->projectCommand("SetSketches",
                                 sketch::fields({{"sketches", sketch::encode({multi})}}));
        QVERIFY(s.idle());
        auto baseModel = base({multi});
        s.client->projectCommand("SetModelSupports", sketch::fields({{"model", baseModel.map()}}));
        QVERIFY(s.idle());

        auto *panel = s.window->findChild<FeaturePanel *>();

        // Feature 1: Selected region (outer rectangle with circle hole)
        panel->begin("Extrude");
        QVERIFY(s.idle());
        auto *profile = s.window->findChild<QComboBox *>("featureProfile");
        profile->setCurrentIndex(profile->findData(multi.id));
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(10);

        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());

        // Feature 2: Reuse SAME sketch without consuming it! Extrude cylinder from hole
        panel->begin("Extrude");
        QVERIFY(s.idle());
        profile->setCurrentIndex(profile->findData(multi.id));
        s.window->findChild<QComboBox *>("featureOperation")->setCurrentText("Add");
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(20);

        s.window->findChild<QComboBox *>("featureProfileMode")->setCurrentText("SelectedRegions");
        bool selectedThroughDialog = false;
        QTimer::singleShot(0, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto *curves = dialog->findChild<QComboBox *>("featureContourCurve");
            dialog->findChild<QPushButton *>("featureContourAddRegion")->click();
            for (int i = 0; i < curves->count(); ++i)
                if (curves->itemText(i).startsWith("Circle"))
                    curves->setCurrentIndex(i);
            dialog->findChild<QPushButton *>("featureContourAddCurve")->click();
            selectedThroughDialog = true;
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        s.window->findChild<QPushButton *>("featureSelectRegions")->click();
        QVERIFY(selectedThroughDialog);
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());

        auto doc = s.document();
        auto intents = doc.value("modeling").toMap().value("intents").toArray();
        QCOMPARE(intents.size(), 2);
        QCOMPARE(intents[1].toMap().value("profile").toMap().value("mode").toString(),
                 QString("SelectedRegions"));
        QCOMPARE(intents[1].toMap().value("profile").toMap().value("regions").toArray().size(), 1);
        checkNear(s.volume(),
                  (.04 * .03 - std::numbers::pi * .005 * .005) * .01 +
                      std::numbers::pi * .005 * .005 * .02,
                  1e-10);
        // A third Boolean must name the stage after the second operation.
        panel->begin("Extrude");
        QVERIFY(s.idle());
        profile->setCurrentIndex(profile->findData(multi.id));
        s.window->findChild<QComboBox *>("featureOperation")->setCurrentText("Add");
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(25);
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());
        auto third = s.document().value("modeling").toMap().value("intents").toArray()[2].toMap();
        QCOMPARE(third.value("target").toMap().value("source").toMap().value("object"),
                 intents[1].toMap().value("id"));
        // Sketch remains intact in document
        QCOMPARE(doc.value("sketches").toArray().size(), 1);
    }

    void t6OpenProfileCut() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }

        // Base box sketch
        sketch::Sketch baseSketch;
        baseSketch.name = "BaseSketch";
        baseSketch.rectangle({0, 0}, {.04, .04});

        // Open line sketch spanning the face
        sketch::Sketch cutSketch;
        cutSketch.name = "CutSketch";
        cutSketch.frame.origin[2] = .02; // top face
        auto pA = cutSketch.point({-.01, .02});
        auto pB = cutSketch.point({.05, .02});
        cutSketch.line(pA, pB);

        s.client->projectCommand(
            "SetSketches", sketch::fields({{"sketches", sketch::encode({baseSketch, cutSketch})}}));
        QVERIFY(s.idle());
        auto baseModel = base({baseSketch, cutSketch});
        s.client->projectCommand("SetModelSupports", sketch::fields({{"model", baseModel.map()}}));
        QVERIFY(s.idle());

        auto *panel = s.window->findChild<FeaturePanel *>();
        // 1. Create base solid block 40x40x20 mm³
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QComboBox *>("featureProfile")
            ->setCurrentIndex(
                s.window->findChild<QComboBox *>("featureProfile")->findData(baseSketch.id));
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(20);
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());

        double totalBlockVol = 0.04 * 0.04 * 0.02; // 3.2e-5 m³
        checkNear(s.volume(), totalBlockVol, 1e-8);

        // 2. Open-profile cut with flip_side = false cutting into block (-Z)
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QComboBox *>("featureProfile")
            ->setCurrentIndex(
                s.window->findChild<QComboBox *>("featureProfile")->findData(cutSketch.id));
        s.window->findChild<QComboBox *>("featureOperation")->setCurrentText("Cut");
        s.window->findChild<QComboBox *>("featureProfileMode")->setCurrentText("OpenChains");
        s.window->findChild<QCheckBox *>("featureFlipSide")->setChecked(false);
        s.window->findChild<QCheckBox *>("featureReverse")->setChecked(true);
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(10);
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());

        // Cut half of the top 10mm (40 x 20 x 10 mm³ = 8000 mm³ cut)
        double volAfterCut1 = s.volume();
        checkNear(volAfterCut1, totalBlockVol - 0.04 * 0.02 * 0.01, 1e-7);

        // Edit cut feature to flip cut side
        auto cutIntents = s.document().value("modeling").toMap().value("intents").toArray();
        QCOMPARE(cutIntents.size(), 2);
        panel->begin({}, cutIntents[1].toMap().value("id").toString());
        QVERIFY(s.idle());
        QVERIFY(panel->active());
        auto *flipCheck = s.window->findChild<QCheckBox *>("featureFlipSide");
        QVERIFY(flipCheck);
        flipCheck->setChecked(true);
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());
        checkNear(s.volume(), totalBlockVol - 0.04 * 0.02 * 0.01, 1e-7);
    }

    void revolveModesAndAngles() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        sketch::Sketch s1;
        s1.name = "RevolveSketch";
        // Rectangle from x=10 to x=20, y=0 to y=10 (offset from Y axis)
        s1.rectangle({.01, 0}, {.02, .01});
        // Construction line along Y axis for revolve
        auto p0 = s1.point({0, -.01});
        auto p1 = s1.point({0, .05});
        auto axisLine = s1.line(p0, p1, true);

        s.client->projectCommand("SetSketches",
                                 sketch::fields({{"sketches", sketch::encode({s1})}}));
        QVERIFY(s.idle());
        auto baseModel = base({s1});
        s.client->projectCommand("SetModelSupports", sketch::fields({{"model", baseModel.map()}}));
        QVERIFY(s.idle());

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Revolve");
        QVERIFY(s.idle());
        QVERIFY(panel->active());
        s.window->findChild<QComboBox *>("featureProfile")
            ->setCurrentIndex(s.window->findChild<QComboBox *>("featureProfile")->findData(s1.id));
        auto *axisCombo = s.window->findChild<QComboBox *>("featureRevolveAxis");
        for (int i = 0; i < axisCombo->count(); ++i) {
            auto d = axisCombo->itemData(i).value<QCborMap>();
            if (d.value("entity").toString() == axisLine) {
                axisCombo->setCurrentIndex(i);
                break;
            }
        }
        s.window->findChild<QDoubleSpinBox *>("featureAngle")->setValue(180); // 180 degrees
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());

        // Annular half-cylinder: R_inner=10mm, R_outer=20mm, H=10mm, angle=pi
        // Volume = pi/2 * (R_outer^2 - R_inner^2) * H = pi/2 * (400 - 100) * 10 = 1500 * pi mm³
        double expectedVol = std::numbers::pi / 2.0 * (0.02 * 0.02 - 0.01 * 0.01) * 0.01;
        checkNear(s.volume(), expectedVol, 1e-8);
    }

    void t8StandaloneDraftAndRepair() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        sketch::Sketch baseSketch;
        baseSketch.name = "BoxBase";
        baseSketch.rectangle({0, 0}, {.02, .01}); // 20x10 mm

        s.client->projectCommand("SetSketches",
                                 sketch::fields({{"sketches", sketch::encode({baseSketch})}}));
        QVERIFY(s.idle());
        auto baseModel = base({baseSketch});
        model::Datum axis;
        axis.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        axis.kind = "DatumAxis";
        axis.mode = "Principal";
        axis.parameters = sketch::fields({{"axis", "Z"}});
        baseModel.datums = {axis};
        baseModel.history.append(axis.id);
        s.client->projectCommand("SetModelSupports", sketch::fields({{"model", baseModel.map()}}));
        QVERIFY(s.idle());

        auto *panel = s.window->findChild<FeaturePanel *>();
        // Base box H=10 mm
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QComboBox *>("featureProfile")
            ->setCurrentIndex(
                s.window->findChild<QComboBox *>("featureProfile")->findData(baseSketch.id));
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(10);
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());

        // Standalone Draft
        panel->begin("Draft");
        QVERIFY(s.idle());
        QVERIFY(panel->active());
        s.window->findChild<QDoubleSpinBox *>("draftStandaloneAngle")->setValue(5);
        s.window->findChild<QCheckBox *>("draftStandaloneOutward")->setChecked(true);
        auto *pullCombo = s.window->findChild<QComboBox *>("draftPull");
        for (int i = 0; i < pullCombo->count(); ++i) {
            auto d = pullCombo->itemData(i).value<QCborMap>();
            if (d.value("object").toString() == axis.id) {
                pullCombo->setCurrentIndex(i);
                break;
            }
        }
        // Viewport draft manipulator interaction
        auto *viewport = s.window->sceneView();
        QVERIFY(viewport);
        viewport->dragDraftAngleHandle(2.0);
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("draftStandaloneAngle")->value(), 7.0);
        viewport->dragDraftAngleHandle(-2.0);
        QCOMPARE(s.window->findChild<QDoubleSpinBox *>("draftStandaloneAngle")->value(), 5.0);

        auto *facesCombo = s.window->findChild<QComboBox *>("draftFaces");
        bool previewOk = false;
        for (int i = 0; i < facesCombo->count(); ++i) {
            facesCombo->setCurrentIndex(i);
            panel->preview();
            wait([&] { return !s.client->outstanding(); });
            if (s.client->state().phase == Phase::PreviewReady) {
                previewOk = true;
                break;
            }
        }
        QVERIFY(previewOk);
        QVERIFY(s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled());
        panel->finish();
        QVERIFY(s.idle());

        // Check draft intent recorded
        auto doc = s.document();
        auto intents = doc.value("modeling").toMap().value("intents").toArray();
        QCOMPARE(intents.size(), 2);
        QCOMPARE(intents[1].toMap().value("kind").toString(), QString("Draft"));

        // A missing face must be repaired through the actual pending native draft.
        auto acceptedRevision = s.client->state().revision;
        auto originalFace = intents[1].toMap().value("faces").toArray()[0].toMap();
        panel->begin({}, intents[1].toMap().value("id").toString());
        QVERIFY(s.idle());
        auto missing = originalFace;
        missing.insert(QStringLiteral("topology"), "face/" + QString(64, '0'));
        facesCombo->addItem("Missing reference", QVariant::fromValue(missing));
        facesCombo->setCurrentIndex(facesCombo->count() - 1);
        panel->preview();
        QVERIFY(s.idle());
        QCOMPARE(s.client->state().phase, Phase::Failed);
        QCOMPARE(s.client->state().revision, acceptedRevision);
        s.window->findChild<QComboBox *>("featureRepairPath")->setCurrentText("faces/0");
        s.window->findChild<QPushButton *>("featureRepairSupports")->click();
        QVERIFY(s.idle());
        auto *repairCombo = s.window->findChild<QComboBox *>("featureRepairCandidate");
        int replacement = -1;
        for (int i = 0; i < repairCombo->count(); ++i)
            if (repairCombo->itemData(i).value<QCborMap>().value("topology") ==
                originalFace.value("topology"))
                replacement = i;
        QVERIFY(replacement >= 0);
        repairCombo->setCurrentIndex(replacement);
        s.window->findChild<QPushButton *>("featureApplyRepair")->click();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        // The original face is restored exactly; change angle to create a real revision.
        s.window->findChild<QDoubleSpinBox *>("draftStandaloneAngle")->setValue(6);
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());
        QVERIFY(!panel->active());
        QCOMPARE(s.client->state().revision, acceptedRevision + 1);
        auto repaired =
            s.document().value("modeling").toMap().value("intents").toArray()[1].toMap();
        QCOMPARE(repaired.value("faces").toArray()[0].toMap(), originalFace);
        auto saved = s.files.filePath("repaired.cadproj");
        s.client->saveProject(saved, true);
        QVERIFY(s.idle());
        s.client->closeProject();
        QVERIFY(s.idle());
        s.client->openProject(saved);
        QVERIFY(s.idle());
        QCOMPARE(s.document().value("modeling").toMap().value("intents").toArray()[1].toMap(),
                 repaired);
    }

    void draftLifecycleAndCancel() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        sketch::Sketch rect;
        rect.name = "LifecycleProfile";
        rect.rectangle({0, 0}, {.02, .02});

        s.client->projectCommand("SetSketches",
                                 sketch::fields({{"sketches", sketch::encode({rect})}}));
        QVERIFY(s.idle());
        auto baseModel = base({rect});
        s.client->projectCommand("SetModelSupports", sketch::fields({{"model", baseModel.map()}}));
        QVERIFY(s.idle());

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QComboBox *>("featureProfile")
            ->setCurrentIndex(
                s.window->findChild<QComboBox *>("featureProfile")->findData(rect.id));
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(10);
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        QVERIFY(s.client->mesh());

        // Cancel via Escape shortcut action restores clean state and clears preview mesh
        auto *cancelAction = s.window->findChild<QAction *>("cancelFeatureAction");
        QVERIFY(cancelAction);
        QVERIFY(cancelAction->isEnabled());
        cancelAction->trigger();
        QVERIFY(!panel->active());
        QVERIFY(!s.client->mesh());
        QVERIFY(s.document().value("modeling").toMap().value("intents").toArray().empty());
    }

    void nativeEffectiveScales_data() {
        QTest::addColumn<double>("dpr");
        QTest::addColumn<QString>("units");
        QTest::addColumn<bool>("inclinedPlane");
        double actual = qEnvironmentVariableIsSet("CAD_NATIVE_TEST")
                            ? qEnvironmentVariable("CAD_EXPECTED_DPR").toDouble()
                            : 1.0;
        QTest::newRow("mm") << actual << QString("mm") << false;
        QTest::newRow("inch-inclined") << actual << QString("in") << true;
    }

    void nativeEffectiveScales() {
        QFETCH(double, dpr);
        QFETCH(QString, units);
        QFETCH(bool, inclinedPlane);
        SessionCM5 s;
        if (!s.start(units, dpr) || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QCOMPARE(s.window->devicePixelRatioF(), dpr);
        double u = domain::toSI(1, "length", units);

        sketch::Sketch sq;
        sq.name = "ScaleTestProfile";
        if (inclinedPlane) {
            sq.frame.origin = {0.01, 0.02, 0.03};
            double c = std::cos(std::numbers::pi / 4.0);
            double sn = std::sin(std::numbers::pi / 4.0);
            sq.frame.u = {c, 0, sn};
            sq.frame.v = {0, 1, 0};
        }
        sq.rectangle({0, 0}, {.02, .02});
        s.client->projectCommand("SetSketches",
                                 sketch::fields({{"sketches", sketch::encode({sq})}}));
        QVERIFY(s.idle());
        auto baseModel = base({sq});
        s.client->projectCommand("SetModelSupports", sketch::fields({{"model", baseModel.map()}}));
        QVERIFY(s.idle());

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QComboBox *>("featureProfile")
            ->setCurrentIndex(s.window->findChild<QComboBox *>("featureProfile")->findData(sq.id));
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(.010 / u);

        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        // Verify visible mesh bounds
        QVERIFY(s.client->mesh());
        QVERIFY(!s.client->mesh()->vertices.isEmpty());
        QVERIFY(s.client->mesh()->maximum != s.client->mesh()->minimum);
        panel->finish();
        QVERIFY(s.idle());

        checkNear(s.volume(), 0.02 * 0.02 * 0.01, 1e-8);
        auto artifacts = qEnvironmentVariable("CAD_ARTIFACT_DIR");
        if (!artifacts.isEmpty()) {
            QVERIFY(wait([&] {
                return s.window->sceneView()->graphicsDescription().contains("initialized 1");
            }));
            QVERIFY(s.window->grab().save(artifacts + "/" + units + ".png"));
        }
    }

    void upstreamMutationAndReopen() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        sketch::Sketch rect;
        rect.name = "MutateProfile";
        rect.rectangle({0, 0}, {.03, .02});

        s.client->projectCommand("SetSketches",
                                 sketch::fields({{"sketches", sketch::encode({rect})}}));
        QVERIFY(s.idle());
        auto baseModel = base({rect});
        s.client->projectCommand("SetModelSupports", sketch::fields({{"model", baseModel.map()}}));
        QVERIFY(s.idle());

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        s.window->findChild<QComboBox *>("featureProfile")
            ->setCurrentIndex(
                s.window->findChild<QComboBox *>("featureProfile")->findData(rect.id));
        s.window->findChild<QDoubleSpinBox *>("featureDepth")->setValue(10);
        panel->preview();
        QVERIFY(wait([&] {
            return s.window->findChild<QPushButton *>("acceptFeatureButton")->isEnabled();
        }));
        panel->finish();
        QVERIFY(s.idle());

        checkNear(s.volume(), 0.03 * 0.02 * 0.01, 1e-8);

        // Undo and redo check
        s.window->command("undo")->trigger();
        QVERIFY(s.idle());
        QVERIFY(s.document().value("modeling").toMap().value("intents").toArray().empty());
        s.window->command("redo")->trigger();
        QVERIFY(s.idle());
        QCOMPARE(s.document().value("modeling").toMap().value("intents").toArray().size(), 1);

        // 1. Upstream mutation: change sketch rectangle to 40x20 via associative support model
        sketch::Sketch mutated;
        mutated.id = rect.id;
        mutated.name = rect.name;
        mutated.rectangle({0, 0}, {.04, .02});
        auto mutatedModel = base({mutated});
        mutatedModel.document = "Self";
        s.client->projectCommand("SetModelSupports",
                                 sketch::fields({{"model", mutatedModel.map()}}));
        QVERIFY(s.idle());

        // Solid automatically followed upstream geometry!
        checkNear(s.volume(), 0.04 * 0.02 * 0.01, 1e-8);

        // 2. Save project and reopen
        auto path = s.files.filePath("cm5_native.cadproj");
        s.client->saveProject(path, true);
        QVERIFY(s.idle());

        s.client->closeProject();
        QVERIFY(s.idle());

        s.client->openProject(path);
        QVERIFY(s.idle());

        auto doc = s.document();
        QVERIFY(doc.contains(QStringLiteral("modeling")));
        auto intents = doc.value("modeling").toMap().value("intents").toArray();
        QCOMPARE(intents.size(), 1);
        checkNear(s.volume(), 0.04 * 0.02 * 0.01, 1e-8);
    }

    // CM5.e.2 course replay, seeded workflows: see the helpers above.
    // T5 Tutorial 1: Direction 1 = 10 mm at 35 degrees inward, Direction 2 = 15 mm.
    void courseT5Tutorial1Draft() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto profile = course_t5::tutorial1();
        auto sketch = course_t5::sketch(profile);
        seed(s, {sketch});
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, sketch.id);
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
        widget<QCheckBox>(s, "featureDraftEnable")->setChecked(true);
        widget<QDoubleSpinBox>(s, "featureDraftAngle")->setValue(35);
        widget<QCheckBox>(s, "featureDraftOutward")->setChecked(false); // course default: inward
        widget<QCheckBox>(s, "featureDirection2Enable")->setChecked(true);
        widget<QDoubleSpinBox>(s, "featureDepth2")->setValue(15);
        // The viewport handles drive the same fields.
        auto *viewport = s.window->sceneView();
        widget<QComboBox>(s, "featureHandleParameter")->setCurrentText("Direction 1 depth");
        viewport->dragExtrudeDepthHandle(5);
        QCOMPARE(widget<QDoubleSpinBox>(s, "featureDepth")->value(), 15.0);
        viewport->dragExtrudeDepthHandle(-5);
        QCOMPARE(widget<QDoubleSpinBox>(s, "featureDepth")->value(), 10.0);
        widget<QComboBox>(s, "featureHandleParameter")->setCurrentText("Direction 1 draft");
        viewport->dragDraftAngleHandle(5);
        QCOMPARE(widget<QDoubleSpinBox>(s, "featureDraftAngle")->value(), 40.0);
        viewport->dragDraftAngleHandle(-5);
        QCOMPARE(widget<QDoubleSpinBox>(s, "featureDraftAngle")->value(), 35.0);
        QVERIFY(previewAndAccept(s));

        auto saved = intents(s);
        QCOMPARE(saved.size(), 1);
        auto f = saved[0].toMap();
        QCOMPARE(f.value("profile").toMap().value("mode").toString(), QString("AllClosed"));
        auto d1 = f.value("direction1").toMap(), d2 = f.value("direction2").toMap();
        QCOMPARE(d1.value("mode").toString(), QString("Blind"));
        checkNear(d1.value("value").toDouble(), .010, 1e-12);
        checkNear(degrees(d1.value("draft").toMap().value("angle").toDouble()), 35, 1e-9);
        QVERIFY(!d1.value("draft").toMap().value("outward").toBool());
        checkNear(d2.value("value").toDouble(), .015, 1e-12);
        checkNear(d2.value("draft").toMap().value("angle").toDouble(), 0, 1e-12);

        // The kernel-free oracle of cm5.course_t5.
        const double angle = 35 * std::numbers::pi / 180;
        const double expected =
            (course_t5::sweptVolume(profile, 10, angle, false) + course_t5::area(profile) * 15) *
            1e-9;
        auto m = measurement(s);
        checkNear(m.value("volume_m3").toDouble(), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t5_tutorial1", expected, expected * 1e-9);
    }

    // T5 Tutorial 2: the stepped section revolved 270 degrees about the centreline.
    void courseT5Tutorial2Revolve() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto steps = course_t5::tutorial2();
        auto sketch = course_t5::sketch(steps);
        auto centreline =
            sketch.line(sketch.point({-.13, 0}, true), sketch.point({.06, 0}, true), true);
        seed(s, {sketch});
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Revolve");
        QVERIFY(s.idle());
        chooseProfile(s, sketch.id);
        auto *axis = widget<QComboBox>(s, "featureRevolveAxis");
        for (int i = 0; i < axis->count(); ++i)
            if (axis->itemData(i).value<QCborMap>().value("entity").toString() == centreline)
                axis->setCurrentIndex(i);
        QCOMPARE(axis->currentData().value<QCborMap>().value("entity").toString(), centreline);
        widget<QDoubleSpinBox>(s, "featureAngle")->setValue(260);
        widget<QComboBox>(s, "featureHandleParameter")->setCurrentText("Direction 1 angle");
        s.window->sceneView()->dragDraftAngleHandle(10);
        QCOMPARE(widget<QDoubleSpinBox>(s, "featureAngle")->value(), 270.0);
        QVERIFY(previewAndAccept(s));

        auto f = intents(s)[0].toMap();
        QCOMPARE(f.value("kind").toString(), QString("Revolve"));
        QCOMPARE(f.value("axis").toMap().value("entity").toString(), centreline);
        checkNear(f.value("direction1").toMap().value("value").toDouble(), 1.5 * std::numbers::pi,
                  1e-12);
        // Pappus on the section: 270 degrees times the first moment about the axis.
        double moment = 0;
        for (auto &e : steps.outer) {
            double c = e.a.x * e.b.y - e.b.x * e.a.y;
            moment += (e.a.y + e.b.y) * c / 6;
        }
        const double expected = 1.5 * std::numbers::pi * moment * 1e-9;
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t5_tutorial2", expected, expected * 1e-9);
    }

    // T5 Tutorial 3: Mid Plane 20, thin One-Direction 3 mm reversed to inward.
    void courseT5Tutorial3Thin() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto hooks = course_t5::tutorial3();
        auto sketch = course_t5::sketch(hooks);
        seed(s, {sketch});
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, sketch.id);
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(20);
        widget<QComboBox>(s, "featureThinMode")->setCurrentText("OneDirection");
        widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(2);
        widget<QCheckBox>(s, "featureThinReverse")->setChecked(false); // inward
        widget<QComboBox>(s, "featureHandleParameter")->setCurrentText("Thickness 1");
        s.window->sceneView()->dragExtrudeDepthHandle(1);
        QCOMPARE(widget<QDoubleSpinBox>(s, "featureThickness1")->value(), 3.0);
        QVERIFY(previewAndAccept(s));

        auto f = intents(s)[0].toMap();
        QCOMPARE(f.value("direction1").toMap().value("mode").toString(), QString("Midplane"));
        checkNear(f.value("direction1").toMap().value("value").toDouble(), .020, 1e-12);
        auto thin = f.value("thin").toMap();
        QCOMPARE(thin.value("mode").toString(), QString("OneDirection"));
        checkNear(thin.value("thickness").toDouble(), .003, 1e-12);
        QVERIFY(!thin.value("reverse").toBool());
        // The wall: the loop minus its inward 3 mm offset, 20 mm long.
        auto cavity = course_t5::offset(hooks, 3);
        QVERIFY(cavity.valid);
        const double expected =
            (course_t5::area(hooks) - course_t5::area(cavity.profile)) * 20 * 1e-9;
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t5_tutorial3", expected, expected * 1e-9);
    }

    // T6 Tutorial 1, features 1-4: the third and fourth select different contours of one
    // sketch through the contour dialog, including a reversed half of the R25 circle.
    void courseT6Tutorial1ContoursAndReuse() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto t = course_t6::tutorial1();
        seed(s, {t.s1, t.s2, t.s3});
        auto *panel = s.window->findChild<FeaturePanel *>();
        auto feature = [&](const sketch::Sketch &sketch, QString operation, auto configure) {
            panel->begin("Extrude");
            QVERIFY(s.idle());
            chooseProfile(s, sketch.id);
            if (!operation.isEmpty())
                widget<QComboBox>(s, "featureOperation")->setCurrentText(operation);
            configure();
            QVERIFY(previewAndAccept(s));
        };
        auto midplane = [&](double depth) {
            widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
            widget<QDoubleSpinBox>(s, "featureDepth")->setValue(depth);
        };
        const double tolerance = t.volume(4) * 1e-9 * 1e-9;
        feature(t.s1, {}, [&] { midplane(70); });
        checkNear(measuredVolume(s), t.volume(1) * 1e-9, tolerance);
        feature(t.s2, "Add", [&] { midplane(62); });
        checkNear(measuredVolume(s), t.volume(2) * 1e-9, tolerance);
        feature(t.s3, "Add", [&] {
            midplane(18);
            QVERIFY(chooseContours(
                s, {{{{t.bottom}, {t.rightSide}, {t.outer, .5, 1, true}, {t.leftSide}}}}));
        });
        checkNear(measuredVolume(s), t.volume(3) * 1e-9, tolerance);
        feature(t.s3, "Add", [&] {
            widget<QDoubleSpinBox>(s, "featureDepth")->setValue(12);
            widget<QCheckBox>(s, "featureDirection2Enable")->setChecked(true);
            widget<QDoubleSpinBox>(s, "featureDepth2")->setValue(34);
            QVERIFY(chooseContours(s, {{{{t.outer}}, {{t.inner, 0, 1, true}}}}));
        });
        if (QTest::currentTestFailed())
            return;
        auto expected = t.volume(4) * 1e-9;
        checkNear(measuredVolume(s), expected, tolerance);

        auto saved = intents(s);
        QCOMPARE(saved.size(), 4);
        auto contour = saved[2].toMap().value("profile").toMap(),
             ring = saved[3].toMap().value("profile").toMap();
        // Both read sketch 3; it is not consumed.
        QCOMPARE(contour.value("sketch").toString(), t.s3.id);
        QCOMPARE(ring.value("sketch").toString(), t.s3.id);
        QCOMPARE(s.document().value("sketches").toArray().size(), 3);
        auto loop = contour.value("regions").toArray()[0].toArray()[0].toArray();
        QCOMPARE(loop.size(), 4);
        auto half = loop[2].toMap();
        QCOMPARE(half.value("entity").toString(), t.outer);
        checkNear(half.value("from").toDouble(), .5, 1e-12);
        checkNear(half.value("to").toDouble(), 1, 1e-12);
        QVERIFY(half.value("reverse").toBool());
        auto holes = ring.value("regions").toArray()[0].toArray();
        QCOMPARE(holes.size(), 2);
        QVERIFY(holes[1].toArray()[0].toMap().value("reverse").toBool());
        checkNear(saved[3].toMap().value("direction2").toMap().value("value").toDouble(), .034,
                  1e-12);
        auto m = measurement(s);
        for (int i = 0; i < 3; ++i) {
            double low[] = {-35, -28, -28}, high[] = {35, 135, 28};
            checkNear(m.value("minimum_m").toArray()[i].toDouble(), low[i] * 1e-3, 1e-9);
            checkNear(m.value("maximum_m").toArray()[i].toDouble(), high[i] * 1e-3, 1e-9);
        }
        undoRedo(s, t.volume(3) * 1e-9, expected, tolerance);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t6_tutorial1", expected, tolerance);
    }

    // T6 Tutorial 2: the open-line cut Through All and its flipped side.
    void courseT6Tutorial2OpenCutSides() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto t = course_t6::tutorial2();
        seed(s, {t.base, t.cut});
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, t.base.id);
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(100);
        QVERIFY(previewAndAccept(s));
        const double tolerance = t.whole * 1e-9 * 1e-9;
        checkNear(measuredVolume(s), t.whole * 1e-9, tolerance);

        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, t.cut.id);
        widget<QComboBox>(s, "featureOperation")->setCurrentText("Cut");
        widget<QComboBox>(s, "featureProfileMode")->setCurrentText("OpenChains");
        widget<QComboBox>(s, "featureExtent")->setCurrentText("ThroughAll");
        widget<QCheckBox>(s, "featureReverse")->setChecked(true); // into the part
        widget<QCheckBox>(s, "featureFlipSide")->setChecked(false);
        QVERIFY(previewAndAccept(s));
        const double kept = (t.whole - t.corner) * 1e-9;
        checkNear(measuredVolume(s), kept, tolerance);
        auto cut = intents(s)[1].toMap();
        QCOMPARE(cut.value("profile").toMap().value("mode").toString(), QString("OpenChains"));
        QCOMPARE(cut.value("direction1").toMap().value("mode").toString(), QString("ThroughAll"));
        QVERIFY(!cut.value("flip_side").toBool());
        QVERIFY(cut.value("reverse").toBool());

        // Flipped with Through All in one direction the part would fall into two bodies: the
        // preview is refused and nothing is accepted.
        auto revision = s.client->state().revision;
        panel->begin({}, cut.value("id").toString());
        QVERIFY(s.idle());
        widget<QCheckBox>(s, "featureFlipSide")->setChecked(true);
        panel->preview();
        QVERIFY(s.idle());
        QTest::qWait(200);
        QVERIFY(!widget<QPushButton>(s, "acceptFeatureButton")->isEnabled());
        QVERIFY2(!widget<QLabel>(s, "featureDiagnostic")->text().isEmpty(),
                 "The refused flip shows no diagnostic");
        // Through All in both directions keeps the corner prism alone.
        widget<QCheckBox>(s, "featureDirection2Enable")->setChecked(true);
        widget<QComboBox>(s, "featureExtent2")->setCurrentText("ThroughAll");
        QVERIFY(previewAndAccept(s));
        QVERIFY(s.client->state().revision > revision);
        const double corner = t.corner * 1e-9;
        checkNear(measuredVolume(s), corner, tolerance);
        cut = intents(s)[1].toMap();
        QVERIFY(cut.value("flip_side").toBool());
        QCOMPARE(cut.value("direction2").toMap().value("mode").toString(), QString("ThroughAll"));
        // Undo returns to the default side; redo to the flipped one.
        s.window->command("undo")->trigger();
        QVERIFY(s.idle());
        QVERIFY(!intents(s)[1].toMap().value("flip_side").toBool());
        checkNear(measuredVolume(s), kept, tolerance);
        s.window->command("redo")->trigger();
        QVERIFY(s.idle());
        QVERIFY(intents(s)[1].toMap().value("flip_side").toBool());
        checkNear(measuredVolume(s), corner, tolerance);
        saveReopen(s, "course_t6_tutorial2", corner, tolerance);
    }

    // CM5.e.3, native part: an upstream sketch edit, a refused feature edit, a worker restart
    // and a saved reopen on the T6 Tutorial 1 course model. The course sketches and the four
    // accepted features are seeded (building them natively is courseT6Tutorial1ContoursAndReuse
    // above); every change from there goes through the sketch editor, the FeaturePanel and the
    // worker client. The store-level mutations are in cm5.course_mutations.
    void courseT6Tutorial1UpstreamEditAndRestart() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        using modeling_fixture::blind;
        using modeling_fixture::body;
        using modeling_fixture::extrude;
        auto t = course_t6::tutorial1();
        auto use = [](QString entity, double from = 0, double to = 1, bool reverse = false) {
            return sketch::fields(
                {{"entity", entity}, {"from", from}, {"to", to}, {"reverse", reverse}});
        };
        auto regions = [&](QCborArray loops) {
            return sketch::fields({{"sketch", t.s3.id},
                                   {"mode", "SelectedRegions"},
                                   {"regions", QCborArray{QCborValue(loops)}}});
        };
        auto midplane = [](double depth) {
            auto d = blind(depth);
            d.insert(QStringLiteral("mode"), "Midplane");
            return d;
        };
        auto f1 = extrude(t.s1.id);
        f1.insert(QStringLiteral("direction1"), midplane(.070));
        auto f1id = f1.value("id").toString();
        auto f2 = extrude(t.s2.id, "Add", body(f1id));
        f2.insert(QStringLiteral("direction1"), midplane(.062));
        auto f3 = extrude(t.s3.id, "Add", body(f2.value("id").toString(), f1id));
        f3.insert(
            QStringLiteral("profile"),
            regions(QCborArray{QCborValue(QCborArray{
                use(t.bottom), use(t.rightSide), use(t.outer, .5, 1, true), use(t.leftSide)})}));
        f3.insert(QStringLiteral("direction1"), midplane(.018));
        auto f4 = extrude(t.s3.id, "Add", body(f3.value("id").toString(), f1id));
        f4.insert(
            QStringLiteral("profile"),
            regions(QCborArray{QCborArray{use(t.outer)}, QCborArray{use(t.inner, 0, 1, true)}}));
        f4.insert(QStringLiteral("direction1"), blind(.012));
        f4.insert(QStringLiteral("direction2"), blind(.034));
        QCborArray course{f1, f2, f3, f4};
        s.client->projectCommand(
            "SetSketches", sketch::fields({{"sketches", sketch::encode({t.s1, t.s2, t.s3})}}));
        QVERIFY(s.idle());
        s.client->projectCommand(
            "SetModelSupports",
            sketch::fields({{"model", base({t.s1, t.s2, t.s3}).map()}, {"intents", course}}));
        QVERIFY(s.idle());
        QCOMPARE(intents(s), course);
        const double tolerance = t.volume(4) * 1e-9 * 1e-9;
        checkNear(measuredVolume(s), t.volume(4) * 1e-9, tolerance);
        if (QTest::currentTestFailed())
            return;

        // Upstream sketch dimension through the sketch editor: the diameter 25 circle of the
        // shared sketch becomes diameter 30. Only the ring (feature 4) uses that circle.
        auto revision = s.client->state().revision;
        auto *sketchPanel = s.window->findChild<SketchPanel *>();
        QVERIFY(sketchPanel);
        sketchPanel->chooseSketch(t.s3.id);
        sketchPanel->editSelected(t.inner);
        QVERIFY(sketchPanel->active());
        auto *radius = widget<QLineEdit>(s, "selectedRadius");
        QVERIFY(radius && !radius->isHidden());
        QCOMPARE(radius->text().toDouble(), 12.5);
        radius->setText("15");
        widget<QPushButton>(s, "applySelectionProperties")->click();
        QVERIFY(s.idle());
        QVERIFY2(s.client->state().phase == Phase::PreviewReady,
                 qPrintable(s.client->state().message));
        // Nothing is accepted until the sketch is finished.
        QCOMPARE(s.client->state().revision, revision);
        sketchPanel->finish();
        QVERIFY(s.idle());
        QVERIFY2(!sketchPanel->active(), qPrintable(s.client->state().message));
        QCOMPARE(s.client->state().revision, revision + 1);
        auto edited = course_t6::tutorial1(110, 15);
        const double expected = edited.volume(4) * 1e-9;
        checkNear(measuredVolume(s), expected, tolerance);
        // The features are as accepted; only their sketch changed.
        QCOMPARE(intents(s), course);
        for (auto &sk : sketch::parse(s.document().value("sketches").toArray()))
            if (sk.id == t.s3.id)
                checkNear(sk.entity(t.inner).radius, .015, 1e-12);
        s.window->command("undo")->trigger();
        QVERIFY(s.idle());
        checkNear(measuredVolume(s), t.volume(4) * 1e-9, tolerance);
        s.window->command("redo")->trigger();
        QVERIFY(s.idle());
        checkNear(measuredVolume(s), expected, tolerance);
        if (QTest::currentTestFailed())
            return;

        // Invalid solid through the FeaturePanel: the ring is 10 wide, so a 45 degree inward
        // draft over its 12 mm closes it. The preview is refused, Accept stays disabled, and
        // cancelling leaves the accepted model.
        revision = s.client->state().revision;
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin({}, f4.value("id").toString());
        QVERIFY(s.idle());
        QVERIFY(panel->active());
        QCOMPARE(widget<QDoubleSpinBox>(s, "featureDepth")->value(), 12.0);
        widget<QCheckBox>(s, "featureDraftEnable")->setChecked(true);
        widget<QDoubleSpinBox>(s, "featureDraftAngle")->setValue(45);
        widget<QCheckBox>(s, "featureDraftOutward")->setChecked(false);
        panel->preview();
        QVERIFY(s.idle());
        QTest::qWait(200);
        QVERIFY(!widget<QPushButton>(s, "acceptFeatureButton")->isEnabled());
        QVERIFY2(!widget<QLabel>(s, "featureDiagnostic")->text().isEmpty(),
                 "The refused draft shows no diagnostic");
        auto *cancel = s.window->findChild<QAction *>("cancelFeatureAction");
        QVERIFY(cancel && cancel->isEnabled());
        cancel->trigger();
        QVERIFY(s.idle());
        QVERIFY(!panel->active());
        QCOMPARE(s.client->state().revision, revision);
        QCOMPARE(intents(s), course);
        checkNear(measuredVolume(s), expected, tolerance);
        if (QTest::currentTestFailed())
            return;

        // Worker restart: the restarted worker recovers the accepted revision.
        auto records = s.client->state().documentRecords;
        s.client->restart();
        QVERIFY(wait([&] {
            return s.client->ready() && s.client->state().projectOpen && !s.client->outstanding();
        }));
        QCOMPARE(s.client->state().revision, revision);
        QCOMPARE(s.client->state().documentRecords, records);
        checkNear(measuredVolume(s), expected, tolerance);
        // Undo still reaches the model before the sketch edit.
        s.window->command("undo")->trigger();
        QVERIFY(s.idle());
        checkNear(measuredVolume(s), t.volume(4) * 1e-9, tolerance);
        s.window->command("redo")->trigger();
        QVERIFY(s.idle());
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t6_tutorial1_edited", expected, tolerance);
    }

    // CM5.e, native course sketches. T6 Tutorial 2 (pages 26-28) with nothing seeded.
    //  1. The base section is drawn on the Front Plane with the Line tool, related and
    //     dimensioned, then extruded Mid Plane 100.
    //  2. A new sketch is put on the base's right face through the support editor. The cut
    //     line is drawn and dimensioned in it, then cut Through All into the part.
    void drawnCourseT6Tutorial2() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto t = course_t6::tutorial2();
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-40, -10}, {40, 70}));
        // Drawn roughly: every vertex is 1 to 3 mm off its place.
        auto line =
            d.lines({{-33, 2}, {28, -1}, {21, 12}, {18, 57}, {-22, 63}, {-19, 9}, {-33, 2}});
        QCOMPARE(line.size(), size_t(6));
        int bottom = line[0], rightSlope = line[1], rightSide = line[2], top = line[3],
            leftSide = line[4], leftSlope = line[5];
        QVERIFY(d.relate("Horizontal", {bottom}));
        QVERIFY(d.relate("Horizontal", {top}));
        QVERIFY(d.relate("Vertical", {rightSide}));
        QVERIFY(d.relate("Vertical", {leftSide}));
        QVERIFY(d.relate("Midpoint", {origin, bottom}));
        QVERIFY(d.relate("Length", {bottom}, "60 mm"));
        QVERIFY(d.relate("Length", {top}, "40 mm"));
        QVERIFY(d.relate("Length", {rightSide}, "50 mm"));
        QVERIFY(d.relate("Equal", {rightSide, leftSide}));
        // The 45 degree line, measured from the bottom line's direction to its own.
        QVERIFY(d.relate("Angle", {bottom, rightSlope}, "135 deg"));
        QVERIFY(d.relate("Equal", {rightSlope, leftSlope}));
        QVERIFY(d.solve());
        auto base = d.finish();
        QVERIFY(base);
        QVERIFY(samePoints(*base, t.base, 1e-12));
        QCOMPARE(base->constraints.size(), size_t(12));

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, base->id);
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(100);
        QVERIFY(previewAndAccept(s));
        const double tolerance = t.whole * 1e-9 * 1e-9;
        checkNear(measuredVolume(s), t.whole * 1e-9, tolerance);

        // The cut sketch goes on the base's right face. Reference Geometry > Edit supports:
        // a new supported sketch, the base feature's face, inspected and chosen exactly.
        auto baseFeature = intents(s)[0].toMap().value("id").toString();
        bool entered = false, attached = false;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *d) {
                entered = true;
                d->findChild<QComboBox *>("supportKind")->setCurrentText("Sketch support");
                auto *target = d->findChild<QComboBox *>("supportTarget");
                target->setCurrentIndex(target->findData(QString()));
                auto *box = d->findChild<QComboBox *>("supportReference0");
                int row = -1;
                for (int i = 0; i < box->count(); ++i) {
                    auto m = box->itemData(i).value<QCborMap>();
                    if (m.value("object") == baseFeature && m.value("role") == "Face")
                        row = i;
                }
                if (row < 0) {
                    qWarning() << "The support editor does not offer the feature's faces";
                    d->reject();
                    return;
                }
                box->setCurrentIndex(row);
                d->findChild<QDoubleSpinBox *>("supportDistance")->setValue(0);
                d->findChild<QDoubleSpinBox *>("supportAngle")->setValue(0);
                auto *inspect = d->findChild<QPushButton *>("supportInspect0");
                wait([&] { return inspect->isEnabled(); });
                QSignalSpy spy(s.client, &Client::supportReferenceResolution);
                inspect->click();
                wait([&] { return !spy.empty() && !s.client->outstanding(); });
                // The planar face at x = +20 mm.
                QCborMap right;
                if (!spy.empty())
                    for (auto value : spy[0][0].value<QCborMap>().value("descriptions").toArray()) {
                        auto m = value.toMap();
                        auto c = m.value("center_si").toArray();
                        if (m.value("geometry_type") == "Plane" &&
                            std::abs(c[0].toDouble() - .02) < 1e-9)
                            right = m.value("reference").toMap();
                    }
                auto *choices = d->findChild<QComboBox *>("supportReplacements");
                int index = choices->findData(QVariant::fromValue(right));
                auto *status = d->findChild<QLabel *>("supportStatus");
                if (index < 0) {
                    qWarning() << "The right face is not among the exact choices:"
                               << status->text();
                    d->reject();
                    return;
                }
                choices->setCurrentIndex(index);
                QTest::mouseClick(d->findChild<QPushButton *>("supportPreview"), Qt::LeftButton);
                if (!wait(
                        [&] { return d->findChild<QPushButton *>("supportApply")->isEnabled(); })) {
                    qWarning() << "Support preview refused:" << status->text();
                    d->reject();
                    return;
                }
                QTest::mouseClick(d->findChild<QPushButton *>("supportApply"), Qt::LeftButton);
                attached = wait([&] { return !d->isVisible(); });
                if (!attached)
                    d->reject();
            },
            "supportEditor");
        s.window->command("supports.edit")->trigger();
        QVERIFY(entered && s.idle());
        QVERIFY2(attached, qPrintable(s.client->state().message));
        auto supports = model::editableSupports(s.document());
        QCOMPARE(supports.attachments.size(), size_t(1));
        // The face's own frame: its origin is the lower corner at z = -50, x runs up the face
        // (world +Y) and y along the part (world +Z); the normal points out of the part.
        auto supported = sketch::parse(s.document().value("sketches").toArray()).back();
        QCOMPARE(supported.id, supports.attachments[0].sketch);
        const sketch::Vec3 corner{.02, .01, -.05}, up{0, 1, 0}, along{0, 0, 1};
        for (int i = 0; i < 3; ++i) {
            checkNear(supported.frame.origin[i], corner[i], 1e-12);
            checkNear(supported.frame.u[i], up[i], 1e-12);
            checkNear(supported.frame.v[i], along[i], 1e-12);
        }

        // The course line runs from 30 below the top at the face's end to 30 along the top
        // edge. The face's edges cannot be referenced from a sketch yet, so three
        // construction lines from the origin stand for them: the end edge (100), across the
        // end to the top (50) and back along the top edge (30).
        QVERIFY(d.edit(supported.id));
        QVERIFY(d.show({-10, -10}, {60, 110}));
        int corner0 = d.origin();
        QVERIFY(corner0 >= 0);
        auto guide = d.lines({{0, 0}, {2, 97}, {47, 103}, {52, 68}}, true);
        QCOMPARE(guide.size(), size_t(3));
        QVERIFY(d.relate("Vertical", {guide[0]}));
        QVERIFY(d.relate("Length", {guide[0]}, "100 mm"));
        QVERIFY(d.relate("Horizontal", {guide[1]}));
        QVERIFY(d.relate("Length", {guide[1]}, "50 mm"));
        QVERIFY(d.relate("Vertical", {guide[2]}));
        QVERIFY(d.relate("Length", {guide[2]}, "30 mm"));
        // The cut line ends on the last guide point (the click snaps to it).
        int before = d.list->count();
        auto cutLine = d.lines({{18, 96}, {52, 68}});
        QCOMPARE(cutLine.size(), size_t(1));
        auto ends = d.rows(before, "Point");
        QCOMPARE(ends.size(), size_t(1)); // only the start is new
        auto guidePoints = d.rows(corner0 + 1, "Point");
        QVERIFY(guidePoints.size() >= 3);
        QVERIFY(d.relate("Coincident", {ends[0], guide[1]}));
        QVERIFY(d.relate("Distance", {guidePoints[0], ends[0]}, "20 mm"));
        QVERIFY(d.solve(false));
        auto cutSketch = d.finish();
        QVERIFY(cutSketch);
        QVERIFY(fullyDefined(s, *cutSketch));
        // In the world the line is the course line: (20, 30, 50) to (20, 60, 20) mm.
        std::vector<sketch::Vec3> drawnEnds;
        for (auto &e : cutSketch->entities)
            if (e.kind == "Line" && !e.construction)
                for (auto &end : {e.a, e.b})
                    drawnEnds.push_back(cutSketch->frame.world(cutSketch->entity(end).point));
        QCOMPARE(drawnEnds.size(), size_t(2));
        if (drawnEnds[0][1] > drawnEnds[1][1])
            std::swap(drawnEnds[0], drawnEnds[1]);
        const sketch::Vec3 low{.02, .03, .05}, high{.02, .06, .02};
        for (int i = 0; i < 3; ++i) {
            checkNear(drawnEnds[0][i], low[i], 1e-12);
            checkNear(drawnEnds[1][i], high[i], 1e-12);
        }

        // Extruded Cut, Through All into the part, default side.
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, cutSketch->id);
        widget<QComboBox>(s, "featureOperation")->setCurrentText("Cut");
        widget<QComboBox>(s, "featureProfileMode")->setCurrentText("OpenChains");
        widget<QComboBox>(s, "featureExtent")->setCurrentText("ThroughAll");
        widget<QCheckBox>(s, "featureReverse")->setChecked(true); // into the part
        widget<QCheckBox>(s, "featureFlipSide")->setChecked(false);
        QVERIFY(previewAndAccept(s));
        const double kept = (t.whole - t.corner) * 1e-9;
        checkNear(measuredVolume(s), kept, tolerance);
        QCOMPARE(intents(s).size(), qsizetype(2));
        undoRedo(s, t.whole * 1e-9, kept, tolerance);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t6_tutorial2_drawn", kept, tolerance);
        // The attachment and both drawn sketches come back with the project.
        QCOMPARE(model::editableSupports(s.document()).attachments.size(), size_t(1));
        QCOMPARE(sketch::parse(s.document().value("sketches").toArray()).size(), size_t(2));
    }

    // T5 Tutorial 3 (pages 38-41) with nothing seeded: the two hooks, their slots and the
    // filleted bridge are drawn as six lines and eight arcs. The arcs that leave a line or
    // another arc smoothly are drawn with the Tangent Arc tool, so they stay tangent; the
    // two bores are 3 Point Arcs between the slot walls.
    void drawnCourseT5Tutorial3() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto hooks = course_t5::tutorial3();
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-55, -25}, {55, 25}));
        // One line, drawn roughly. Returns its row and the rows of its two ends.
        struct Segment {
            int line = -1, a = -1, b = -1;
        };
        auto segment = [&](sketch::Vec2 a, sketch::Vec2 b) {
            int first = d.list->count();
            auto line = d.lines({a, b});
            auto ends = d.rows(first, "Point");
            return line.size() == 1 && ends.size() == 2 ? Segment{line[0], ends[0], ends[1]}
                                                        : Segment{};
        };
        // The row of the centre point an arc tool made with the arc.
        auto centreOf = [&](int arc) {
            return arc > 0 && d.list->item(arc - 1)->text().startsWith("Point ") ? arc - 1 : -1;
        };
        const sketch::Vec2 bottomLeft{-29, -17}, bottomRight{31, -19}, bridgeRight{7, -2},
            bridgeLeft{-7, -4}, touchRight{13, 3}, touchLeft{-13, 3};
        auto bottom = segment(bottomLeft, bottomRight);
        auto outerRight = segment({35, 18.5}, {33, 9}), innerRight = segment({27, 7}, {25, 17});
        auto bridge = segment(bridgeRight, bridgeLeft);
        auto innerLeft = segment({-25, 18.5}, {-27, 8}), outerLeft = segment({-33, 9}, {-35, 17});
        for (auto &line : {bottom, outerRight, innerRight, bridge, innerLeft, outerLeft})
            QVERIFY(line.line >= 0);

        // Each fillet leaves the bridge tangent, and each hook leaves its fillet tangent and
        // ends on the top of the slot's inner wall.
        int filletRight = d.tangentArc(bridgeRight, {11, -1.4}, touchRight);
        int hookRight = d.tangentArc(touchRight, {14.2, 6.8}, {25, 17});
        int filletLeft = d.tangentArc(bridgeLeft, {-11, -4.6}, touchLeft);
        int hookLeft = d.tangentArc(touchLeft, {-11.8, 6.8}, {-25, 18.5});
        // The outside of each hook leaves the bottom line tangent and ends on the top of the
        // slot's outer wall.
        int backRight = d.tangentArc(bottomRight, {35, -19.1}, {35, 18.5});
        int backLeft = d.tangentArc(bottomLeft, {-33, -16.9}, {-35, 17});
        // The bores, between the bottoms of the slot walls.
        int boreRight = d.arc({33, 9}, {27, 7}, {30, -9});
        int boreLeft = d.arc({-27, 8}, {-33, 9}, {-30, -9});
        for (int arc : {filletRight, hookRight, filletLeft, hookLeft, backRight, backLeft,
                        boreRight, boreLeft})
            QVERIFY(arc >= 0 && centreOf(arc) >= 0);
        QCOMPARE(d.rows(0, "Line").size(), size_t(6));
        QCOMPARE(d.rows(0, "Arc").size(), size_t(8));
        // Six tangent joins, and eight arc ends joined to the line ends they were clicked on.
        auto *relations = widget<QListWidget>(s, "sketchConstraints");
        QCOMPARE(relations->findItems("Tangent at endpoints", Qt::MatchExactly).size(), 6);
        QCOMPARE(relations->findItems("Coincident endpoint", Qt::MatchExactly).size(), 8);

        // Each hook is one R18 circle about one centre, with its R9 bore; the left hook
        // equals the right one.
        QVERIFY(d.relate("Coradial", {backRight, hookRight}));
        QVERIFY(d.relate("Coradial", {backLeft, hookLeft}));
        QVERIFY(d.relate("Concentric", {boreRight, backRight}));
        QVERIFY(d.relate("Concentric", {boreLeft, backLeft}));
        QVERIFY(d.relate("Radius", {backRight}, "18 mm"));
        QVERIFY(d.relate("Equal", {backLeft, backRight}));
        QVERIFY(d.relate("Radius", {boreRight}, "9 mm"));
        QVERIFY(d.relate("Equal", {boreLeft, boreRight}));
        QVERIFY(d.relate("Radius", {filletRight}, "6 mm"));
        QVERIFY(d.relate("Equal", {filletLeft, filletRight}));
        // The centres are level with the origin, 60 apart, the origin midway.
        int right = centreOf(backRight), left = centreOf(backLeft);
        QVERIFY(d.relate("Horizontal", {origin, right}));
        QVERIFY(d.relate("Horizontal", {origin, left}));
        QVERIFY(d.dimension("HorizontalDistance", {origin, right}, "30 mm"));
        QVERIFY(d.relate("Distance", {left, right}, "60 mm"));
        // The 8 wide slots, centred on the hooks.
        for (auto &wall : {outerRight, innerRight, innerLeft, outerLeft})
            QVERIFY(d.relate("Vertical", {wall.line}));
        QVERIFY(d.dimension("HorizontalDistance", {right, outerRight.a}, "4 mm"));
        QVERIFY(d.dimension("HorizontalDistance", {innerRight.b, outerRight.a}, "8 mm"));
        QVERIFY(d.dimension("HorizontalDistance", {outerLeft.b, left}, "4 mm"));
        QVERIFY(d.dimension("HorizontalDistance", {outerLeft.b, innerLeft.a}, "8 mm"));
        // The bridge, 15 above the bottom line.
        QVERIFY(d.relate("Horizontal", {bridge.line}));
        QVERIFY(d.dimension("VerticalDistance", {bottom.b, bridge.a}, "15 mm"));
        QVERIFY(d.solve());
        auto drawn = d.finish();
        QVERIFY(drawn);

        // The course loop: its line ends, and the centres of its arcs.
        std::vector<sketch::Vec2> course;
        for (auto &e : hooks.outer)
            if (e.arc)
                course.push_back(e.c);
            else {
                course.push_back(e.a);
                course.push_back(e.b);
            }
        QCOMPARE(course.size(), size_t(20));
        QVERIFY(hasPoints(*drawn, course, 1e-9));

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, drawn->id);
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(20);
        widget<QComboBox>(s, "featureThinMode")->setCurrentText("OneDirection");
        widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(3);
        widget<QCheckBox>(s, "featureThinReverse")->setChecked(false); // inward
        QVERIFY(previewAndAccept(s));
        // The wall: the loop minus its inward 3 mm offset, 20 mm long.
        auto cavity = course_t5::offset(hooks, 3);
        QVERIFY(cavity.valid);
        const double expected =
            (course_t5::area(hooks) - course_t5::area(cavity.profile)) * 20 * 1e-9;
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t5_tutorial3_drawn", expected, expected * 1e-9);
    }

    // T6 Tutorial 1 (pages 5-12) with nothing seeded: three sketches drawn on the Right
    // Plane, the last one read by two features through the contour dialog.
    //
    // The desktop's Right Plane sketch has its horizontal along world +Y and its vertical
    // along +Z; the course's has -Z and +Y. The sketches are drawn as the course shows them
    // on screen, so the part is the course part turned a quarter turn about X.
    //
    // The course converts the first feature's R28 edge into sketch 2. Convert Entities
    // makes a read-only sketch of its own here, which cannot hold the three lines, so the
    // edge is drawn: a 3 Point Arc between the line ends, concentric with the origin, R28.
    void drawnCourseT6Tutorial1() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto t = course_t6::tutorial1();
        Drawing d(s);
        auto *panel = s.window->findChild<FeaturePanel *>();
        auto feature = [&](const QString &sketch, QString operation, auto configure) {
            panel->begin("Extrude");
            QVERIFY(s.idle());
            chooseProfile(s, sketch);
            if (!operation.isEmpty())
                widget<QComboBox>(s, "featureOperation")->setCurrentText(operation);
            configure();
            QVERIFY(previewAndAccept(s));
        };
        auto midplane = [&](double depth) {
            widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
            widget<QDoubleSpinBox>(s, "featureDepth")->setValue(depth);
        };
        const double tolerance = t.volume(4) * 1e-9 * 1e-9;

        // Sketch 1: diameter 56 and 32 circles at the origin.
        QVERIFY(d.begin("YZ"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-40, -40}, {40, 40}));
        int big = d.circle({.4, -.3}, {24, 11}), bore = d.circle({-.3, .2}, {-9, 10});
        QVERIFY(big >= 0 && bore >= 0);
        QVERIFY(d.dimension("Diameter", {big}, "56 mm"));
        QVERIFY(d.dimension("Diameter", {bore}, "32 mm"));
        QVERIFY(d.solve());
        auto s1 = d.finish();
        QVERIFY(s1);
        // Both circles took the origin point as their centre.
        QVERIFY(hasPoints(*s1, {}, 0));
        feature(s1->id, {}, [&] { midplane(70); });
        checkNear(measuredVolume(s), t.volume(1) * 1e-9, tolerance);

        // Sketch 2: lines 50 apart up to a line 40 above the origin, closed by the R28 arc.
        const double meet = std::sqrt(28. * 28 - 25 * 25);
        QVERIFY(d.begin("YZ"));
        origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-40, -40}, {40, 50}));
        int first = d.list->count();
        auto wall = d.lines({{27, 9}, {28, 43}, {-22, 37}, {-27, 15}});
        QCOMPARE(wall.size(), size_t(3));
        auto corner = d.rows(first, "Point");
        QCOMPARE(corner.size(), size_t(4));
        int edge = d.arc({27, 9}, {-27, 15}, {2, 31});
        QVERIFY(edge >= 0);
        // Both arc ends were clicked on line ends and are joined to them.
        QCOMPARE(widget<QListWidget>(s, "sketchConstraints")
                     ->findItems("Coincident endpoint", Qt::MatchExactly)
                     .size(),
                 2);
        QVERIFY(d.relate("Vertical", {wall[0]}));
        QVERIFY(d.relate("Horizontal", {wall[1]}));
        QVERIFY(d.relate("Vertical", {wall[2]}));
        QVERIFY(d.relate("Length", {wall[1]}, "50 mm"));
        QVERIFY(d.dimension("HorizontalDistance", {origin, corner[1]}, "25 mm"));
        QVERIFY(d.dimension("VerticalDistance", {origin, corner[1]}, "40 mm"));
        QVERIFY(d.relate("Concentric", {edge, origin}));
        QVERIFY(d.relate("Radius", {edge}, "28 mm"));
        QVERIFY(d.solve(false));
        auto s2 = d.finish();
        QVERIFY(s2);
        QVERIFY(fullyDefined(s, *s2));
        // The four line ends, and the arc's own centre on the origin.
        QVERIFY(hasPoints(*s2, {{25, meet}, {25, 40}, {-25, 40}, {-25, meet}, {0, 0}}, 1e-9));
        feature(s2->id, "Add", [&] { midplane(62); });
        checkNear(measuredVolume(s), t.volume(2) * 1e-9, tolerance);

        // Sketch 3: diameter 50 and 25 circles 110 above the origin, lines tangent to the 50
        // circle down to a line 40 above the origin.
        QVERIFY(d.begin("YZ"));
        origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-40, -10}, {40, 145}));
        first = d.list->count();
        int outer = d.circle({3, 106}, {26, 114}), inner = d.circle({3, 106}, {12, 112});
        QVERIFY(outer >= 0 && inner >= 0);
        auto centre = d.rows(first, "Point");
        QCOMPARE(centre.size(), size_t(1)); // the second circle took the first one's centre
        first = d.list->count();
        auto side = d.lines({{-29, 104}, {-22, 43}, {28, 37}, {23, 113}});
        QCOMPARE(side.size(), size_t(3));
        int leftSide = side[0], bottom = side[1], rightSide = side[2];
        auto end = d.rows(first, "Point");
        QCOMPARE(end.size(), size_t(4));
        QVERIFY(d.relate("Vertical", {origin, centre[0]}));
        QVERIFY(d.relate("Distance", {origin, centre[0]}, "110 mm"));
        QVERIFY(d.dimension("Diameter", {outer}, "50 mm"));
        QVERIFY(d.dimension("Diameter", {inner}, "25 mm"));
        QVERIFY(d.relate("Horizontal", {bottom}));
        QVERIFY(d.relate("Vertical", {leftSide}));
        QVERIFY(d.relate("Vertical", {rightSide}));
        QVERIFY(d.relate("Tangent", {leftSide, outer}));
        QVERIFY(d.relate("Tangent", {rightSide, outer}));
        // Each tangent line ends level with the centre, at its point of tangency.
        QVERIFY(d.relate("Horizontal", {end[0], centre[0]}));
        QVERIFY(d.relate("Horizontal", {end[3], centre[0]}));
        QVERIFY(d.dimension("VerticalDistance", {origin, end[1]}, "40 mm"));
        const QString outerId = d.id(outer), innerId = d.id(inner), bottomId = d.id(bottom),
                      rightId = d.id(rightSide), leftId = d.id(leftSide);
        QVERIFY(d.solve(false));
        auto s3 = d.finish();
        QVERIFY(s3);
        QVERIFY(fullyDefined(s, *s3));
        QVERIFY(hasPoints(*s3, {{0, 110}, {-25, 110}, {-25, 40}, {25, 40}, {25, 110}}, 1e-9));
        checkNear(s3->entity(outerId).radius, .025, 1e-12);
        checkNear(s3->entity(innerId).radius, .0125, 1e-12);

        // The bottom contour, under the lower half of the 50 circle.
        feature(s3->id, "Add", [&] {
            midplane(18);
            QVERIFY(
                chooseContours(s, {{{{bottomId}, {rightId}, {outerId, .5, 1, true}, {leftId}}}}));
        });
        checkNear(measuredVolume(s), t.volume(3) * 1e-9, tolerance);
        // The ring between the circles, from the same sketch.
        feature(s3->id, "Add", [&] {
            widget<QDoubleSpinBox>(s, "featureDepth")->setValue(12);
            widget<QCheckBox>(s, "featureDirection2Enable")->setChecked(true);
            widget<QDoubleSpinBox>(s, "featureDepth2")->setValue(34);
            QVERIFY(chooseContours(s, {{{{outerId}}, {{innerId, 0, 1, true}}}}));
        });
        if (QTest::currentTestFailed())
            return;
        auto expected = t.volume(4) * 1e-9;
        checkNear(measuredVolume(s), expected, tolerance);

        auto saved = intents(s);
        QCOMPARE(saved.size(), 4);
        // Both read sketch 3; it is not consumed.
        QCOMPARE(saved[2].toMap().value("profile").toMap().value("sketch").toString(), s3->id);
        QCOMPARE(saved[3].toMap().value("profile").toMap().value("sketch").toString(), s3->id);
        QCOMPARE(s.document().value("sketches").toArray().size(), 3);
        // The course part, turned a quarter turn about X: 70 long, 163 from the bottom of the
        // 56 cylinder to the top of the 50 circle.
        auto m = measurement(s);
        for (int i = 0; i < 3; ++i) {
            double low[] = {-35, -28, -28}, high[] = {35, 28, 135};
            checkNear(m.value("minimum_m").toArray()[i].toDouble(), low[i] * 1e-3, 1e-9);
            checkNear(m.value("maximum_m").toArray()[i].toDouble(), high[i] * 1e-3, 1e-9);
        }
        undoRedo(s, t.volume(3) * 1e-9, expected, tolerance);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t6_tutorial1_drawn", expected, tolerance);
    }

    // T5 Tutorial 2 (pages 32-37) with nothing seeded: the stepped section and its
    // centreline are drawn on the Front Plane, dimensioned with centreline diameters as the
    // course does, and revolved 270 degrees about the centreline.
    void drawnCourseT5Tutorial2() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto steps = course_t5::tutorial2();
        std::vector<sketch::Vec2> corners;
        for (auto &e : steps.outer)
            corners.push_back(e.a);
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-135, -15}, {60, 100}));
        // The centreline, from the origin to the left end of the section.
        auto axis = d.lines({{0, 0}, {-118, 3}}, true);
        QCOMPARE(axis.size(), size_t(1));
        QVERIFY(d.relate("Horizontal", {axis[0]}));
        QVERIFY(d.relate("Length", {axis[0]}, "120 mm"));
        // The 18 lines, every corner off by 1 to 1.5 mm. (Two rough corners closer than the
        // canvas snap distance would merge into one point.)
        std::vector<sketch::Vec2> rough;
        for (size_t i = 0; i < corners.size(); ++i)
            rough.push_back({corners[i].x + (i % 2 ? 1.5 : -1.5), corners[i].y + (i % 3 ? -1 : 1)});
        rough.push_back(rough.front());
        int first = d.list->count();
        auto line = d.lines(rough);
        QCOMPARE(line.size(), size_t(18));
        QCOMPARE(d.rows(first, "Point").size(), size_t(18));
        // A centreline diameter on a line keeps both its ends at that radius, so the five
        // dimensioned lines take no Horizontal relation (the solve would report it
        // redundant); the other four do.
        std::vector<int> vertical;
        for (size_t i = 1; i < line.size(); i += 2)
            vertical.push_back(line[i]);
        QVERIFY(d.relate("Horizontal", {line[4], line[6], line[12], line[14]}));
        QVERIFY(d.relate("Vertical", vertical));
        // Diameters 30, 60, 80, 160 and 170 about the centreline.
        QVERIFY(d.dimension("CenterlineDiameter", {line[0], axis[0]}, "30 mm"));
        QVERIFY(d.dimension("CenterlineDiameter", {line[2], axis[0]}, "60 mm"));
        QVERIFY(d.dimension("CenterlineDiameter", {line[16], axis[0]}, "80 mm"));
        QVERIFY(d.dimension("CenterlineDiameter", {line[8], axis[0]}, "160 mm"));
        QVERIFY(d.dimension("CenterlineDiameter", {line[10], axis[0]}, "170 mm"));
        // Equal risers and equal treads.
        for (int riser : {7, 11, 13, 15})
            QVERIFY(d.relate("Equal", {line[5], line[riser]}));
        for (int tread : {6, 10, 12, 14})
            QVERIFY(d.relate("Equal", {line[4], line[tread]}));
        QVERIFY(d.relate("Length", {line[4]}, "40 mm"));
        // Along the axis: the origin on the right end of the hub, which is 120 long with a
        // 70 shoulder, and the 35 flange.
        QVERIFY(d.relate("Coincident", {origin, line[1]}));
        QVERIFY(d.relate("Length", {line[0]}, "120 mm"));
        QVERIFY(d.relate("Length", {line[2]}, "70 mm"));
        QVERIFY(d.relate("Length", {line[8]}, "35 mm"));
        QVERIFY(d.solve());
        auto section = d.finish();
        QVERIFY(section);
        QVERIFY(hasPoints(*section, corners, 1e-9));
        QString centreline;
        for (auto &e : section->entities)
            if (e.kind == "Line" && e.construction)
                centreline = e.id;
        QVERIFY(!centreline.isEmpty());

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Revolve");
        QVERIFY(s.idle());
        chooseProfile(s, section->id);
        auto *axisChoice = widget<QComboBox>(s, "featureRevolveAxis");
        for (int i = 0; i < axisChoice->count(); ++i)
            if (axisChoice->itemData(i).value<QCborMap>().value("entity").toString() == centreline)
                axisChoice->setCurrentIndex(i);
        QCOMPARE(axisChoice->currentData().value<QCborMap>().value("entity").toString(),
                 centreline);
        widget<QDoubleSpinBox>(s, "featureAngle")->setValue(270);
        QVERIFY(previewAndAccept(s));
        // Pappus on the course section: 270 degrees times the first moment about the axis.
        double moment = 0;
        for (auto &e : steps.outer) {
            double c = e.a.x * e.b.y - e.b.x * e.a.y;
            moment += (e.a.y + e.b.y) * c / 6;
        }
        const double expected = 1.5 * std::numbers::pi * moment * 1e-9;
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t5_tutorial2_drawn", expected, expected * 1e-9);
    }
};

int main(int argc, char **argv) {
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    WorkflowContractsCM5 tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "workflow_contracts_cm5.moc"
