// SolidWorks-parity workspace checks against a real worker in a marked disposable root.
#include "../core_modeling/ModelingFixture.hpp"
#include "../module4/Fixture.hpp"
#include "FeaturePanel.hpp"
#include "MainWindow.hpp"
#include "SketchPanel.hpp"
#include "model/SupportEditing.hpp"
#include "render/Viewport.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QOpenGLContext>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QSurfaceFormat>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>
#include <QWheelEvent>
#include <cstdio>
#include <functional>
using namespace cad;
using namespace modeling_fixture;
using sketch::fields;
namespace {
bool waitFor(std::function<bool()> ready, int ms = 20000) {
    QElapsedTimer timer;
    timer.start();
    while (!ready() && timer.elapsed() < ms)
        QTest::qWait(5);
    return ready();
}
struct Session {
    QTemporaryDir root{QDir::tempPath() + "/cad-module9-parity-XXXXXX"};
    std::unique_ptr<MainWindow> window;
    Client *client = nullptr;
    bool start() {
        if (!root.isValid())
            return false;
        QFile marker(root.filePath(".cad-test-root"));
        if (!marker.open(QIODevice::WriteOnly))
            return false;
        marker.write("disposable\n");
        marker.close();
        QSettings settings(root.filePath("settings.ini"), QSettings::IniFormat);
        settings.setValue("startup/offerRecovery", false);
        settings.sync();
        if (!launch())
            return false;
        client->newProject("Part", "Bracket", "mm");
        return waitFor(
            [&] { return !client->outstanding() && !client->state().activeDocument.isEmpty(); });
    }
    // Opens a main window (a new application session) on the root and its settings file.
    bool launch() {
        window = std::make_unique<MainWindow>(root.filePath("settings.ini"), nullptr, root.path());
        window->resize(1400, 900);
        window->show();
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST")) {
            window->raise();
            window->activateWindow();
            if (!QTest::qWaitForWindowExposed(window.get()))
                return false;
        }
        client = window->workerClient();
        return waitFor([&] { return client->ready() && !client->outstanding(); });
    }
    bool idle() {
        QTest::qWait(20);
        return waitFor([&] { return !client->outstanding(); });
    }
    QCborMap document() const {
        for (auto value : client->state().documentRecords)
            if (value.toMap().value("id") == client->state().activeDocument)
                return value.toMap();
        return {};
    }
};
QTreeWidgetItem *partRow(QTreeWidget *tree) {
    return tree->topLevelItemCount() ? tree->topLevelItem(0) : nullptr;
}
// Visible FeatureManager rows; the rollback bar is a separator with no text and is checked
// separately.
QStringList visibleChildren(QTreeWidgetItem *item) {
    QStringList names;
    for (int i = 0; i < item->childCount(); ++i)
        if (!item->child(i)->isHidden() &&
            item->child(i)->data(0, Qt::UserRole + 8).toString() != "RollbackBar")
            names.append(item->child(i)->text(0));
    return names;
}
QTreeWidgetItem *child(QTreeWidgetItem *item, QString text) {
    for (int i = 0; i < item->childCount(); ++i)
        if (item->child(i)->text(0) == text)
            return item->child(i);
    return nullptr;
}
// Opens the FeatureManager context menu for an item and returns its enabled action texts.
QStringList menuFor(QTreeWidget *tree, QTreeWidgetItem *item, QString trigger = {}) {
    QStringList texts;
    // Poll for the popup: under load it may open well after a fixed delay.
    QTimer poll;
    poll.setInterval(20);
    int tries = 0;
    QObject::connect(&poll, &QTimer::timeout, [&] {
        if (++tries > 150)
            poll.stop();
        if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
            poll.stop();
            QAction *chosen = nullptr;
            for (auto *action : menu->actions())
                if (!action->isSeparator()) {
                    texts.append(action->text() + (action->isEnabled() ? "" : " (disabled)"));
                    if (action->text() == trigger)
                        chosen = action;
                }
            if (chosen)
                chosen->trigger();
            menu->close();
        }
    });
    poll.start();
    tree->scrollToItem(item);
    emit tree->customContextMenuRequested(tree->visualItemRect(item).center());
    QTest::qWait(80);
    return texts;
}
// Right-click Front Plane → Sketch, draw a rectangle by mouse and Finish Sketch.
bool rectangleOnFront(Session &s, sketch::Vec2 a, sketch::Vec2 b) {
    auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
    auto *sketchPanel = s.window->findChild<SketchPanel *>();
    auto *canvas = sketchPanel->canvas();
    auto *part = partRow(tree);
    part->setExpanded(true);
    // Qt Test stops printing warnings after its limit, so the failing step goes to stderr.
    auto failed = [](const char *step) {
        std::fprintf(stderr, "rectangleOnFront: %s\n", step);
        std::fflush(stderr);
        return false;
    };
    // The tree greys out Sketch while the worker has a request outstanding. A user would
    // wait a moment and right-click again, so the helper does the same.
    QStringList offered;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (!s.idle())
            return failed("the worker did not go idle before the menu was opened");
        offered = menuFor(tree, child(part, "Front Plane"), "Sketch");
        if (!offered.contains("Sketch (disabled)"))
            break;
    }
    if (!waitFor([&] { return sketchPanel->active() && canvas->isVisible(); }, 5000)) {
        auto *featurePanel = s.window->findChild<FeaturePanel *>();
        std::fprintf(stderr,
                     "rectangleOnFront: menu offered [%s], ready %d, outstanding %d, "
                     "feature panel active %d\n",
                     qPrintable(offered.join(", ")), int(s.client->ready()),
                     int(s.client->outstanding()), int(featurePanel && featurePanel->active()));
        return failed("the sketch did not open within 5 s");
    }
    auto frame = canvas->viewFrame(); // Front Plane: X right, Y up, normal +Z
    if (frame.u != sketch::Vec3{1, 0, 0} || frame.v != sketch::Vec3{0, 1, 0})
        return failed("the view frame is not the Front Plane");
    s.window->command("sketch.tool.Rectangle")->trigger();
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->screen(a).toPoint());
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->screen(b).toPoint());
    if (!s.idle())
        return failed("the worker did not go idle after drawing");
    s.window->command("sketch.finish")->trigger();
    if (!waitFor([&] { return !sketchPanel->active() && !s.client->outstanding(); }, 10000))
        return failed("Finish Sketch did not complete within 10 s");
    return true;
}
// Runs a feature command with its default inputs and accepts it once the preview is ready.
bool acceptCommand(Session &s, const char *command) {
    auto *featurePanel = s.window->findChild<FeaturePanel *>();
    s.window->command(command)->trigger();
    if (!waitFor([&] { return featurePanel->active(); }, 5000))
        return false;
    auto *ok = featurePanel->findChild<QPushButton *>("acceptFeatureButton");
    if (!waitFor([&] { return ok->isEnabled(); }, 15000))
        return false;
    ok->click();
    return waitFor([&] { return !featurePanel->active() && !s.client->outstanding(); }, 15000);
}
// SP-F: rejects empty-viewport evidence. Counts pixels darker than the lightest part
// shade; the gradient background is never darker than 0.80 in any channel.
double partCoverage(Viewport *viewport) {
    auto image = viewport->grabFramebuffer().convertToFormat(QImage::Format_RGB32);
    if (image.isNull())
        return 0;
    qint64 part = 0;
    for (int y = 0; y < image.height(); y += 2)
        for (int x = 0; x < image.width(); x += 2) {
            auto c = image.pixelColor(x, y);
            if (std::max({c.red(), c.green(), c.blue()}) < 196)
                ++part;
        }
    return double(part) / ((image.width() / 2 + 1) * (image.height() / 2 + 1));
}
} // namespace
class ParityWorkspace : public QObject {
    Q_OBJECT
  private slots:
    void featureManagerTree() {
        Session s;
        QVERIFY(s.start());
        sketch::Sketch first, second, spare;
        first.name = "Sketch1";
        first.rectangle({0, 0}, {.06, .04});
        second.name = "Sketch2";
        second.circle(second.point({.03, .02}), .008);
        spare.name = "Sketch3";
        spare.rectangle({.07, 0}, {.08, .01});
        auto boss = extrude(first.id);
        boss.insert(QStringLiteral("direction1"), blind(.02));
        auto cut = extrude(second.id, "Cut", body(boss.value("id").toString()));
        auto model = model::editSupportedSketches(
            s.document(), sketch::encode(std::vector<sketch::Sketch>{first, second, spare}));
        s.client->projectCommand("SetModelSupports", fields({{"model", model.map()},
                                                             {"intents", QCborArray{boss, cut}}}));
        QVERIFY(s.idle());
        QVERIFY(waitFor([&] { return bool(s.client->mesh()); }));
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        QVERIFY(tree && tree->isHeaderHidden());
        // SP-B: outside sketch editing the Part is shown in 3D; only the unabsorbed Sketch3
        // (4 lines) is drawn, Sketch1/Sketch2 are absorbed by their features.
        auto *viewport3D = s.window->findChild<Viewport *>();
        auto *sketchCanvas = s.window->findChild<SketchPanel *>()->canvas();
        QVERIFY(viewport3D->isVisible() && !sketchCanvas->isVisible());
        QVERIFY(waitFor([&] { return viewport3D->displayedSketchSegments().size() == 8; }, 3000));
        auto *part = partRow(tree);
        QVERIFY(part);
        QCOMPARE(part->text(0), QString("Bracket"));
        part->setExpanded(true);
        QCOMPARE(visibleChildren(part),
                 QStringList({"Material <not specified>", "Front Plane", "Top Plane", "Right Plane",
                              "Origin", "Boss-Extrude1", "Cut-Extrude1", "Sketch3"}));
        // Nothing is rolled back, so the rollback bar is the last row (SolidWorks).
        QCOMPARE(part->child(part->childCount() - 1)->data(0, Qt::UserRole + 8).toString(),
                 QString("RollbackBar"));
        auto *bossRow = child(part, "Boss-Extrude1");
        QVERIFY(bossRow && bossRow->childCount() == 1);
        QCOMPARE(bossRow->child(0)->text(0), QString("Sketch1"));
        QCOMPARE(child(part, "Cut-Extrude1")->child(0)->text(0), QString("Sketch2"));
        QCOMPARE(child(part, "Front Plane")->data(0, Qt::UserRole + 4).toString(), QString("XY"));
        QCOMPARE(child(part, "Top Plane")->data(0, Qt::UserRole + 4).toString(), QString("XZ"));
        QCOMPARE(child(part, "Right Plane")->data(0, Qt::UserRole + 4).toString(), QString("YZ"));

        auto planeMenu = menuFor(tree, child(part, "Top Plane"));
        QVERIFY2(planeMenu.contains("Sketch"), qPrintable(planeMenu.join(", ")));
        // Selecting the plane row may start worker work (datum geometry); commands are
        // correctly disabled until it settles.
        QVERIFY(s.idle());
        auto featureMenu = menuFor(tree, bossRow);
        QVERIFY2(featureMenu.contains("Edit Feature") && featureMenu.contains("Edit Sketch"),
                 qPrintable(featureMenu.join(", ")));

        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            QTest::qWait(300);
            QVERIFY(s.window->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                          "/parity-tree.png"));
            auto *vp = s.window->findChild<Viewport *>();
            auto *modes = s.window->findChild<QComboBox *>("viewMode");
            for (auto m : {"Wireframe", "Shaded", "Shaded with edges"}) {
                modes->setCurrentText(m);
                QTest::qWait(100);
                vp->grabFramebuffer().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                           "/parity-viewport-" + QString(m).replace(' ', '_') +
                                           ".png");
            }
        }

        // Edit Sketch from the consuming feature opens Sketch1, as in SolidWorks.
        menuFor(tree, bossRow, "Edit Sketch");
        auto *sketchPanel = s.window->findChild<SketchPanel *>();
        QVERIFY(waitFor([&] { return sketchPanel->active(); }, 3000));
        QCOMPARE(sketchPanel->sketchId(), first.id);
        // SP-B: the sketch is edited inside the 3D graphics area, over the model, with the
        // camera Normal To the sketch plane: canvas and viewport agree pixel for pixel.
        auto *viewport = s.window->findChild<Viewport *>();
        auto *canvas = sketchPanel->canvas();
        QVERIFY(viewport->isVisible() && canvas->isVisible());
        QVERIFY(viewport->isAncestorOf(canvas) && canvas->overlayMode());
        auto agrees = [&](sketch::Vec2 local) {
            auto w = canvas->viewFrame().world(local);
            auto projected = viewport->project(QVector3D(w[0], w[1], w[2]) * 1000.f);
            auto drawn = canvas->mapTo(viewport, canvas->screen(local));
            return (projected - drawn).manhattanLength() < 2;
        };
        QVERIFY(waitFor([&] { return agrees({0, 0}) && agrees({.06, .04}); }, 3000));
        // Zooming the sketch keeps the model registered underneath.
        QWheelEvent zoom(QPointF(200, 150), canvas->mapToGlobal(QPointF(200, 150)), {},
                         QPoint(0, 240), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &zoom);
        QVERIFY(waitFor([&] { return agrees({0, 0}) && agrees({.06, .04}); }, 3000));
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            canvas->fit();
            QVERIFY(waitFor([&] { return agrees({.06, .04}); }, 3000));
            QTest::qWait(200);
            auto image = viewport->grabFramebuffer();
            image.setDevicePixelRatio(1);
            {
                QPainter painter(&image);
                painter.scale(image.width() / double(viewport->width()),
                              image.height() / double(viewport->height()));
                // Render only what the overlay paints, as the compositor shows it over GL.
                canvas->render(&painter, canvas->mapTo(viewport, QPoint(0, 0)), QRegion(),
                               QWidget::DrawChildren);
            }
            QVERIFY(image.save(qEnvironmentVariable("CAD_ARTIFACT_DIR") + "/parity-sketch.png"));
            // Window grab composes the GL texture with child widgets like the backing store.
            QVERIFY(s.window->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                          "/parity-sketch-window.png"));
        }
        sketchPanel->discard();
        QVERIFY(s.idle());
        QVERIFY(waitFor([&] { return !canvas->isVisible() && viewport->isVisible(); }, 3000));
        // Edit Feature opens the Boss-Extrude1 definition in the PropertyManager.
        part = partRow(tree);
        part->setExpanded(true);
        menuFor(tree, child(part, "Boss-Extrude1"), "Edit Feature");
        auto *featurePanel = s.window->findChild<FeaturePanel *>();
        QVERIFY(waitFor([&] { return featurePanel->active(); }, 3000));
        featurePanel->discard();
        QVERIFY(s.idle());

        // SP-E: Extruded Cut opens the Extrude PropertyManager as a cut named Cut-Extrude2.
        auto *cutCommand = s.window->command("extrude.cut");
        QVERIFY(cutCommand && cutCommand->text() == "Extruded Cut");
        QVERIFY(waitFor([&] { return cutCommand->isEnabled(); }, 3000));
        cutCommand->trigger();
        QVERIFY(waitFor([&] { return featurePanel->active(); }, 3000));
        QCOMPARE(featurePanel->findChild<QComboBox *>("featureOperation")->currentText(),
                 QString("Cut"));
        QCOMPARE(featurePanel->findChild<QLineEdit *>("featureName")->text(),
                 QString("Cut-Extrude2"));
        // SP-D: PropertyManager header names the command and carries OK/Cancel; the preview
        // updates by itself once the default inputs are valid.
        auto *pageTitle = featurePanel->findChild<QLabel *>("featureTitle");
        QCOMPARE(pageTitle->text(), QString("Cut-Extrude"));
        // The profile defaults to the latest sketch no feature has absorbed (Sketch3, which
        // lies off the body here), as in SolidWorks; this cut uses Sketch1 instead.
        auto *profile = featurePanel->findChild<QComboBox *>("featureProfile");
        QCOMPARE(profile->currentText(), QString("Sketch3"));
        profile->setCurrentText("Sketch1");
        auto *ok = featurePanel->findChild<QPushButton *>("acceptFeatureButton");
        QCOMPARE(ok->accessibleName(), QString("OK"));
        QVERIFY2(waitFor([&] { return ok->isEnabled(); }, 10000),
                 qPrintable(featurePanel->findChild<QLabel *>("featureDiagnostic")->text()));
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            QTest::qWait(300);
            QVERIFY(s.window->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                          "/parity-propertymanager.png"));
        }
        // Switching to a boss renames the untouched default, as SolidWorks does.
        featurePanel->findChild<QComboBox *>("featureOperation")->setCurrentText("Add");
        QCOMPARE(featurePanel->findChild<QLineEdit *>("featureName")->text(),
                 QString("Boss-Extrude2"));
        QCOMPARE(pageTitle->text(), QString("Boss-Extrude"));
        // SolidWorks group boxes: only the groups this command uses have headers, and a
        // header collapses its rows. Values carry units instead of eight decimals.
        auto *depthField = featurePanel->findChild<QDoubleSpinBox *>("featureDepth");
        QVERIFY2(depthField->text().endsWith("mm") && !depthField->text().contains("000"),
                 qPrintable(depthField->text()));
        auto *direction1 = featurePanel->groupHeader("Direction 1");
        QVERIFY(direction1 && direction1->isVisibleTo(featurePanel));
        for (auto title : {"From", "Direction 2", "Thin Feature", "Feature Scope"})
            QVERIFY2(featurePanel->groupHeader(title)->isVisibleTo(featurePanel), title);
        QVERIFY(!featurePanel->groupHeader("Axis of Revolution")->isVisibleTo(featurePanel));
        QVERIFY(depthField->isVisibleTo(featurePanel));
        direction1->click();
        QVERIFY(!depthField->isVisibleTo(featurePanel) && direction1->isVisibleTo(featurePanel));
        direction1->click();
        QVERIFY(depthField->isVisibleTo(featurePanel));
        // Esc in the PropertyManager cancels the command.
        QTest::keyClick(depthField, Qt::Key_Escape);
        QVERIFY(waitFor([&] { return !featurePanel->active(); }, 3000));
        QVERIFY(s.idle());
        // Measure and density tools live on the Evaluate page, not the feature page.
        auto *tabs = s.window->findChild<QTabWidget *>("commandTabs");
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->tabText(i) == "Evaluate")
                tabs->setCurrentIndex(i);
        auto *pages = s.window->findChild<QStackedWidget *>("propertyPages");
        auto *evaluatePage = s.window->findChild<QWidget *>("evaluationProperties");
        QVERIFY(waitFor([&] { return pages->currentWidget() == evaluatePage; }, 3000));
        auto *measureButton = s.window->findChild<QPushButton *>("measurePartButton");
        QVERIFY(evaluatePage->isAncestorOf(measureButton));
        QVERIFY(!featurePanel->isAncestorOf(measureButton));
        tabs->setCurrentIndex(0);
    }
    void solidWorksChrome() {
        Session s;
        QVERIFY(s.start());
        // SP-B: a new Part opens in the 3D graphics area, not a 2D sketch canvas.
        auto *viewport = s.window->findChild<Viewport *>();
        QVERIFY(waitFor([&] { return viewport->isVisible(); }, 3000));
        QVERIFY(!s.window->findChild<SketchPanel *>()->canvas()->isVisible());
        QStringList menus;
        for (auto *action : s.window->menuBar()->actions())
            menus.append(action->text().remove('&'));
        QCOMPARE(menus, QStringList({"File", "Edit", "View", "Insert", "Tools", "Window", "Help"}));
        QCOMPARE(s.window->command("extrude")->text(), QString("Extruded Boss/Base"));
        QCOMPARE(s.window->command("hole")->text(), QString("Hole Wizard"));
        // Developer probes are not part of the user menus.
        QMenu *file = s.window->menuBar()->actions().first()->menu();
        QVERIFY(!file->actions().contains(s.window->command("reference")));
        // Heads-up View toolbar lives on the graphics area and holds display controls.
        auto *headsUp = s.window->findChild<QToolBar *>("viewportToolbar");
        QVERIFY(headsUp && headsUp->parentWidget() == viewport);
        QVERIFY(headsUp->isAncestorOf(s.window->findChild<QComboBox *>("viewMode")));
        QVERIFY(headsUp->actions().contains(s.window->command("view.Isometric")));
    }
    // SP-H: sketches in the graphics area are selectable and follow Hide/Show.
    void sketchPickingAndVisibility() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        auto *viewport = s.window->findChild<Viewport *>();
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY(waitFor([&] { return !viewport->displayedSketchSegments().isEmpty(); }, 3000));
        auto *part = partRow(tree);
        part->setExpanded(true);
        auto *sketchRow = child(part, "Sketch1");
        QVERIFY(sketchRow);
        auto sketchId = sketchRow->data(0, Qt::UserRole + 3).toString();
        // Click the bottom edge of the rectangle (y = 0 in the Front Plane).
        s.window->command("view.Front")->trigger();
        QTest::qWait(50);
        auto edge = viewport->project({30, 0, 0}).toPoint();
        QCOMPARE(viewport->pickSketch(edge), sketchId);
        QVERIFY(viewport->pickSketch(viewport->project({30, 20, 0})).isEmpty());
        tree->clearSelection();
        QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, edge);
        QCOMPARE(viewport->highlightedSketch(), sketchId);
        QVERIFY(tree->currentItem() && tree->currentItem()->text(0) == "Sketch1");
        // A click on empty space clears the sketch highlight.
        QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QVERIFY(viewport->highlightedSketch().isEmpty());
        // FeatureManager Hide/Show removes and restores the sketch curves.
        QCOMPARE(menuFor(tree, sketchRow, "Hide").contains("Hide"), true);
        QVERIFY(waitFor([&] { return viewport->displayedSketchSegments().isEmpty(); }, 3000));
        part = partRow(tree);
        part->setExpanded(true);
        QVERIFY(menuFor(tree, child(part, "Sketch1"), "Show").contains("Show"));
        QVERIFY(waitFor([&] { return !viewport->displayedSketchSegments().isEmpty(); }, 3000));
        // An extrude absorbs Sketch1, which hides it; Show displays the absorbed sketch.
        auto *featurePanel = s.window->findChild<FeaturePanel *>();
        s.window->command("extrude")->trigger();
        QVERIFY(waitFor([&] { return featurePanel->active(); }, 5000));
        auto *ok = featurePanel->findChild<QPushButton *>("acceptFeatureButton");
        QVERIFY(waitFor([&] { return ok->isEnabled(); }, 15000));
        ok->click();
        QVERIFY(
            waitFor([&] { return !featurePanel->active() && !s.client->outstanding(); }, 15000));
        QVERIFY(waitFor([&] { return viewport->displayedSketchSegments().isEmpty(); }, 3000));
        part = partRow(tree);
        part->setExpanded(true);
        auto *boss = child(part, "Boss-Extrude1");
        QVERIFY(boss && boss->childCount() == 1);
        QVERIFY(menuFor(tree, boss->child(0), "Show").contains("Show"));
        QVERIFY(waitFor([&] { return !viewport->displayedSketchSegments().isEmpty(); }, 3000));
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR") && viewport->context() &&
            viewport->context()->isValid()) {
            s.window->command("view.Isometric")->trigger();
            QTest::qWait(100);
            QVERIFY(viewport->grabFramebuffer().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                                     "/parity-sketch-shown.png"));
        }
    }
    // SP-I: Suppress/Unsuppress/Delete on modeling features from the FeatureManager.
    void suppressAndDeleteModelingFeatures() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY2(acceptCommand(s, "extrude"), qPrintable(s.client->state().message));
        QVERIFY(rectangleOnFront(s, {.02, .01}, {.04, .03}));
        QVERIFY2(acceptCommand(s, "extrude.cut"), qPrintable(s.client->state().message));
        QVERIFY(waitFor([&] { return s.client->mesh() && s.client->mesh()->faceIds.size() > 6; },
                        10000));
        auto row = [&](QString name) {
            auto *part = partRow(tree);
            part->setExpanded(true);
            return child(part, name);
        };
        auto faces = [&] { return s.client->mesh() ? s.client->mesh()->faceIds.size() : 0; };
        QCOMPARE(row("Cut-Extrude1")->data(0, Qt::UserRole + 8).toString(), QString("Intent"));

        // Suppress: the cut disappears from the part but stays (greyed) in the tree.
        auto suppressMenu = menuFor(tree, row("Cut-Extrude1"), "Suppress");
        QVERIFY2(suppressMenu.contains("Suppress"), qPrintable(suppressMenu.join(", ")));
        QVERIFY2(waitFor([&] { return s.idle() && faces() == 6; }, 15000),
                 qPrintable(QString("%1 faces; %2; %3")
                                .arg(faces())
                                .arg(s.client->state().message)
                                .arg(row("Cut-Extrude1")->toolTip(0))));
        QVERIFY(row("Cut-Extrude1")->toolTip(0).endsWith("(suppressed)"));
        auto capture = [&](const char *name) {
            if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
                s.window->command("view.Isometric")->trigger();
                QTest::qWait(300);
                QVERIFY(
                    s.window->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") + "/" + name));
            }
        };
        capture("parity-suppressed.png");
        auto menu = menuFor(tree, row("Cut-Extrude1"));
        QVERIFY2(menu.contains("Unsuppress") && menu.contains("Unsuppress with Dependents") &&
                     menu.contains("Edit Feature (disabled)"),
                 qPrintable(menu.join(", ")));
        QVERIFY(menuFor(tree, row("Cut-Extrude1"), "Unsuppress").contains("Unsuppress"));
        QVERIFY(waitFor([&] { return s.idle() && faces() > 6; }, 15000));
        QVERIFY(!row("Cut-Extrude1")->toolTip(0).endsWith("(suppressed)"));

        // SP-J: suppressing the boss suppresses the cut that depends on it, as in SolidWorks.
        auto suppressed = [&](QString name) {
            return row(name)->toolTip(0).endsWith("(suppressed)");
        };
        QVERIFY(menuFor(tree, row("Boss-Extrude1"), "Suppress").contains("Suppress"));
        QVERIFY2(waitFor([&] { return s.idle() && suppressed("Cut-Extrude1"); }, 15000),
                 qPrintable(s.client->state().message));
        QVERIFY(suppressed("Boss-Extrude1") && faces() == 0);
        capture("parity-suppressed-children.png");
        // Unsuppressing the cut brings back the boss it needs.
        QVERIFY(menuFor(tree, row("Cut-Extrude1"), "Unsuppress").contains("Unsuppress"));
        QVERIFY(waitFor([&] { return s.idle() && faces() > 6; }, 15000));
        QVERIFY(!suppressed("Boss-Extrude1") && !suppressed("Cut-Extrude1"));

        // Confirm Delete lists dependents and absorbed sketches. `answer` sets its options.
        QString deleteText;
        std::function<void(QDialog *)> answer;
        QTimer confirm;
        confirm.setInterval(20);
        QObject::connect(&confirm, &QTimer::timeout, [&] {
            if (auto *box = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                if (box->objectName() == "confirmDeleteFeature") {
                    confirm.stop();
                    deleteText = box->findChild<QLabel *>("deleteItems")->text();
                    answer(box);
                    box->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Yes)->click();
                }
        });
        auto option = [](QDialog *box, const char *name) {
            return box->findChild<QCheckBox *>(name);
        };
        // Clearing "Delete child features" would leave the cut without its body: refused.
        auto revision = s.client->state().revision;
        bool childOffered = false;
        answer = [&](QDialog *box) {
            childOffered = option(box, "deleteChildFeatures")->isEnabled() &&
                           option(box, "deleteChildFeatures")->isChecked();
            if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR"))
                QVERIFY(box->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                         "/parity-confirm-delete.png"));
            option(box, "deleteChildFeatures")->setChecked(false);
        };
        confirm.start();
        QVERIFY(menuFor(tree, row("Boss-Extrude1"), "Delete...").contains("Delete..."));
        QVERIFY2(childOffered && deleteText.contains("Dependent features: Cut-Extrude1"),
                 qPrintable(deleteText));
        QMessageBox *failure = nullptr;
        QVERIFY(waitFor(
            [&] { return (failure = s.window->findChild<QMessageBox *>("intentChangeFailed")); },
            15000));
        QVERIFY2(failure->text().startsWith("Cannot delete Boss-Extrude1"),
                 qPrintable(failure->text()));
        failure->close();
        QVERIFY(s.idle());
        QCOMPARE(s.client->state().revision, revision);
        // The unchanged part is displayed as current again.
        QVERIFY(waitFor([&] { return s.idle() && !s.client->state().stale; }, 10000));
        capture("parity-delete-refused.png");
        QVERIFY(row("Boss-Extrude1") && row("Cut-Extrude1") && faces() > 6);

        // Delete the cut; its sketch is kept and released to the top level.
        answer = [&](QDialog *box) {
            QVERIFY(!option(box, "deleteChildFeatures")->isEnabled());
            QVERIFY(option(box, "deleteAbsorbedFeatures")->isEnabled() &&
                    !option(box, "deleteAbsorbedFeatures")->isChecked());
        };
        confirm.start();
        auto deleteMenu = menuFor(tree, row("Cut-Extrude1"), "Delete...");
        QVERIFY2(deleteMenu.contains("Delete..."), qPrintable(deleteMenu.join(", ")));
        QVERIFY2(deleteText.contains("Absorbed features: Sketch2"), qPrintable(deleteText));
        QVERIFY(waitFor([&] { return s.idle() && faces() == 6; }, 15000));
        QVERIFY(!row("Cut-Extrude1"));
        QVERIFY(row("Sketch2"));
        QVERIFY(row("Boss-Extrude1") && row("Boss-Extrude1")->childCount() == 1);
        // Delete the boss with its absorbed sketch: both leave the tree.
        answer = [&](QDialog *box) { option(box, "deleteAbsorbedFeatures")->setChecked(true); };
        confirm.start();
        QVERIFY(menuFor(tree, row("Boss-Extrude1"), "Delete...").contains("Delete..."));
        QVERIFY(waitFor([&] { return s.idle() && !row("Boss-Extrude1"); }, 15000));
        QVERIFY(!row("Sketch1") && row("Sketch2") && faces() == 0);
    }
    // SP-K: the SolidWorks rollback bar in the FeatureManager.
    void rollbackBar() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY2(acceptCommand(s, "extrude"), qPrintable(s.client->state().message));
        QVERIFY(rectangleOnFront(s, {.02, .01}, {.04, .03}));
        QVERIFY2(acceptCommand(s, "extrude.cut"), qPrintable(s.client->state().message));
        auto faces = [&] { return s.client->mesh() ? s.client->mesh()->faceIds.size() : 0; };
        QVERIFY(waitFor([&] { return s.idle() && faces() > 6; }, 10000));
        // The tree is rebuilt after each change: look the part row up every time.
        auto part = [&] {
            auto *row = partRow(tree);
            row->setExpanded(true);
            return row;
        };
        // Intent rows and the bar in tree order; rolled-back rows end with '*'.
        auto rows = [&] {
            QStringList out;
            auto *p = part();
            for (int i = 0; i < p->childCount(); ++i) {
                auto *row = p->child(i);
                auto role = row->data(0, Qt::UserRole + 8).toString();
                if (role == "RollbackBar")
                    out.append("|");
                else if (role == "Intent")
                    out.append(row->text(0) +
                               (row->toolTip(0).contains("(rolled back)") ? "*" : ""));
            }
            return out;
        };
        auto bar = [&]() -> QTreeWidgetItem * {
            auto *p = part();
            for (int i = 0; i < p->childCount(); ++i)
                if (p->child(i)->data(0, Qt::UserRole + 8).toString() == "RollbackBar")
                    return p->child(i);
            return nullptr;
        };
        QCOMPARE(rows(), (QStringList{"Boss-Extrude1", "Cut-Extrude1", "|"}));
        QVERIFY(tree->itemWidget(bar(), 0) &&
                tree->itemWidget(bar(), 0)->objectName() == "rollbackBar");
        auto settle = [&](QStringList expected) {
            return waitFor([&] { return s.idle() && rows() == expected; }, 15000);
        };

        // Rollback on a feature moves the bar above it; the cut is not rebuilt.
        QVERIFY(menuFor(tree, child(part(), "Cut-Extrude1"), "Rollback").contains("Rollback"));
        QVERIFY2(settle({"Boss-Extrude1", "|", "Cut-Extrude1*"}), qPrintable(rows().join(" ")));
        QVERIFY(waitFor([&] { return faces() == 6; }, 10000));
        QVERIFY(menuFor(tree, child(part(), "Cut-Extrude1")).contains("Edit Feature (disabled)"));
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            s.window->command("view.Isometric")->trigger();
            QTest::qWait(300);
            QVERIFY(s.window->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                          "/parity-rollback.png"));
        }

        // A new feature goes in above the bar. It takes the next number and the rolled-back
        // cut keeps its name, as in SolidWorks (SP-L stored names).
        QVERIFY(rectangleOnFront(s, {.045, .01}, {.055, .03}));
        QVERIFY2(acceptCommand(s, "extrude.cut"), qPrintable(s.client->state().message));
        QVERIFY2(settle({"Boss-Extrude1", "Cut-Extrude2", "|", "Cut-Extrude1*"}),
                 qPrintable(rows().join(" ")));
        auto oneCut = faces();
        QVERIFY(oneCut > 6);

        // Roll to End rebuilds both cuts; Roll to Previous restores the bar.
        QVERIFY(menuFor(tree, bar(), "Roll to End").contains("Roll to End"));
        QVERIFY2(settle({"Boss-Extrude1", "Cut-Extrude2", "Cut-Extrude1", "|"}),
                 qPrintable(rows().join(" ") + " " + s.client->state().message));
        QVERIFY(waitFor([&] { return faces() > oneCut; }, 10000));
        QVERIFY(menuFor(tree, bar(), "Roll to Previous").contains("Roll to Previous"));
        QVERIFY(settle({"Boss-Extrude1", "Cut-Extrude2", "|", "Cut-Extrude1*"}));
        QVERIFY(menuFor(tree, bar(), "Roll Forward").contains("Roll Forward"));
        QVERIFY(settle({"Boss-Extrude1", "Cut-Extrude2", "Cut-Extrude1", "|"}));

        // Dragging the bar: drop it on the upper half of the first cut.
        auto drag = [&](QPoint to) {
            auto from = tree->visualItemRect(bar()).center();
            QTest::mousePress(tree->viewport(), Qt::LeftButton, {}, from);
            QTest::mouseMove(tree->viewport(), to);
            QTest::mouseRelease(tree->viewport(), Qt::LeftButton, {}, to);
        };
        auto rect = tree->visualItemRect(child(part(), "Cut-Extrude2"));
        drag({rect.center().x(), rect.top() + 2});
        QVERIFY2(settle({"Boss-Extrude1", "|", "Cut-Extrude2*", "Cut-Extrude1*"}),
                 qPrintable(rows().join(" ")));
        QVERIFY(waitFor([&] { return faces() == 6; }, 10000));
        // Dragging below the last row rolls to the end.
        drag({tree->viewport()->width() / 2, tree->viewport()->height() - 2});
        QVERIFY2(settle({"Boss-Extrude1", "Cut-Extrude2", "Cut-Extrude1", "|"}),
                 qPrintable(rows().join(" ")));
    }
    // SP-L: Rename (F2 or the menu) edits a name in place. Names are stored, so deleting
    // or inserting other features never renumbers a feature.
    void renameFeatures() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY2(acceptCommand(s, "extrude"), qPrintable(s.client->state().message));
        QVERIFY(rectangleOnFront(s, {.01, .01}, {.02, .03}));
        QVERIFY2(acceptCommand(s, "extrude.cut"), qPrintable(s.client->state().message));
        QVERIFY(rectangleOnFront(s, {.04, .01}, {.05, .03}));
        QVERIFY2(acceptCommand(s, "extrude.cut"), qPrintable(s.client->state().message));
        auto part = [&] {
            auto *row = partRow(tree);
            row->setExpanded(true);
            return row;
        };
        auto rows = [&] {
            QStringList out;
            auto *p = part();
            for (int i = 0; i < p->childCount(); ++i)
                if (p->child(i)->data(0, Qt::UserRole + 8).toString() == "Intent")
                    out.append(p->child(i)->text(0));
            return out;
        };
        auto settle = [&](QStringList expected) {
            return waitFor([&] { return s.idle() && rows() == expected; }, 15000);
        };
        auto stored = [&](int index) {
            auto intents = s.document().value("modeling").toMap().value("intents").toArray();
            return intents[index].toMap().value("name").toString();
        };
        QVERIFY2(settle({"Boss-Extrude1", "Cut-Extrude1", "Cut-Extrude2"}),
                 qPrintable(rows().join(" ")));
        // Features made at the end are numbered in tree order: nothing is stored.
        QVERIFY(stored(0).isEmpty() && stored(1).isEmpty() && stored(2).isEmpty());
        auto editor = [&]() -> QLineEdit * {
            QLineEdit *found = nullptr;
            waitFor(
                [&] {
                    found = tree->viewport()->findChild<QLineEdit *>();
                    return found && found->isVisible();
                },
                3000);
            return found;
        };
        auto type = [&](QLineEdit *line, const QString &text, Qt::Key key = Qt::Key_Return) {
            line->selectAll();
            QTest::keyClicks(line, text);
            QTest::keyClick(line, key);
        };
        auto *notice = s.window->findChild<QLabel *>("notification");

        // F2 on the selected feature edits its name in place.
        tree->setCurrentItem(child(part(), "Cut-Extrude1"));
        QTest::keyClick(tree, Qt::Key_F2);
        auto *line = editor();
        QVERIFY(line);
        QCOMPARE(line->text(), QString("Cut-Extrude1"));
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            line->selectAll();
            QTest::keyClicks(line, "Window");
            QVERIFY(s.window->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                          "/parity-rename.png"));
        }
        type(line, "Window");
        QVERIFY2(settle({"Boss-Extrude1", "Window", "Cut-Extrude2"}), qPrintable(rows().join(" ")));
        QCOMPARE(stored(1), QString("Window"));

        // Rename from the menu. A name already in use is refused, whatever its case.
        auto revision = s.client->state().revision;
        QVERIFY(menuFor(tree, child(part(), "Boss-Extrude1"), "Rename").contains("Rename"));
        QVERIFY(line = editor());
        type(line, "window");
        QVERIFY(waitFor([&] { return notice->text().contains("already in use"); }, 3000));
        QVERIFY(settle({"Boss-Extrude1", "Window", "Cut-Extrude2"}));
        QCOMPARE(s.client->state().revision, revision);
        // Esc leaves the name unchanged.
        tree->setCurrentItem(child(part(), "Boss-Extrude1"));
        QTest::keyClick(tree, Qt::Key_F2);
        QVERIFY(line = editor());
        type(line, "Discarded", Qt::Key_Escape);
        QVERIFY(settle({"Boss-Extrude1", "Window", "Cut-Extrude2"}));
        QCOMPARE(s.client->state().revision, revision);

        // A profile sketch renames from its own row.
        auto *sketchRow = child(part(), "Boss-Extrude1")->child(0);
        QCOMPARE(sketchRow->text(0), QString("Sketch1"));
        QVERIFY(menuFor(tree, sketchRow, "Rename").contains("Rename"));
        QVERIFY(line = editor());
        type(line, "Base outline");
        QVERIFY(waitFor(
            [&] {
                return s.idle() &&
                       child(part(), "Boss-Extrude1")->child(0)->text(0) == "Base outline";
            },
            15000));

        // Deleting Window leaves Cut-Extrude2 with its name, as in SolidWorks.
        QTimer confirm;
        confirm.setInterval(20);
        QObject::connect(&confirm, &QTimer::timeout, [&] {
            if (auto *box = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                if (box->objectName() == "confirmDeleteFeature") {
                    confirm.stop();
                    box->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Yes)->click();
                }
        });
        confirm.start();
        QVERIFY(menuFor(tree, child(part(), "Window"), "Delete...").contains("Delete..."));
        QVERIFY2(settle({"Boss-Extrude1", "Cut-Extrude2"}), qPrintable(rows().join(" ")));
        QCOMPARE(stored(1), QString("Cut-Extrude2"));
        // Renaming back to the tree-order name stores nothing.
        tree->setCurrentItem(child(part(), "Cut-Extrude2"));
        QTest::keyClick(tree, Qt::Key_F2);
        QVERIFY(line = editor());
        type(line, "Cut-Extrude1");
        QVERIFY(settle({"Boss-Extrude1", "Cut-Extrude1"}));
        QVERIFY(stored(1).isEmpty());
        // Undo restores the previous name.
        s.window->command("undo")->trigger();
        QVERIFY(settle({"Boss-Extrude1", "Cut-Extrude2"}));
    }
    // SP-M: Parent/Child... on a FeatureManager row lists its parents and children.
    void parentChildDialog() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY2(acceptCommand(s, "extrude"), qPrintable(s.client->state().message));
        QVERIFY(rectangleOnFront(s, {.02, .01}, {.04, .03}));
        QVERIFY2(acceptCommand(s, "extrude.cut"), qPrintable(s.client->state().message));
        QVERIFY(waitFor([&] { return s.idle() && s.client->mesh(); }, 10000));
        auto part = [&] {
            auto *row = partRow(tree);
            row->setExpanded(true);
            return row;
        };
        // Opens Parent/Child... on `row` and returns "Parents: a, b | Children: c".
        auto relations = [&](QTreeWidgetItem *row, const QString &capture = {}) {
            QString text;
            QTimer poll;
            poll.setInterval(20);
            QObject::connect(&poll, &QTimer::timeout, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog || dialog->objectName() != "parentChildDialog")
                    return;
                poll.stop();
                auto *list = dialog->findChild<QTreeWidget *>("parentChildTree");
                QStringList groups;
                for (int i = 0; i < list->topLevelItemCount(); ++i) {
                    auto *group = list->topLevelItem(i);
                    QStringList names;
                    for (int j = 0; j < group->childCount(); ++j)
                        names.append(group->child(j)->text(0));
                    groups.append(group->text(0) + ": " + names.join(", "));
                }
                text = groups.join(" | ");
                if (!capture.isEmpty() && qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR"))
                    dialog->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") + "/" + capture);
                dialog->reject();
            });
            poll.start();
            auto menu = menuFor(tree, row, "Parent/Child...");
            waitFor([&] { return !text.isEmpty(); }, 3000);
            return menu.contains("Parent/Child...") ? text : QString("no menu entry");
        };
        QCOMPARE(relations(child(part(), "Cut-Extrude1"), "parity-parent-child.png"),
                 QString("Parents: Boss-Extrude1, Sketch2 | Children: None"));
        QCOMPARE(relations(child(part(), "Boss-Extrude1")),
                 QString("Parents: Sketch1 | Children: Cut-Extrude1"));
        QCOMPARE(relations(child(part(), "Boss-Extrude1")->child(0)),
                 QString("Parents: Front Plane | Children: Boss-Extrude1"));
        QCOMPARE(relations(child(part(), "Front Plane")),
                 QString("Parents: None | Children: Sketch1, Sketch2"));
        QCOMPARE(relations(child(part(), "Top Plane")), QString("Parents: None | Children: None"));
    }
    // SP-N: Hide/Show is kept per document in the user's settings. It survives saving,
    // closing and a new session that opens the saved project, and changes no revision.
    void hideShowPersists() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        auto *viewport = s.window->findChild<Viewport *>();
        auto *browser = s.window->findChild<QTreeWidget *>("datumBrowser");
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY(waitFor([&] { return !viewport->displayedSketchSegments().isEmpty(); }, 3000));
        auto part = [&] {
            auto *row = partRow(tree);
            row->setExpanded(true);
            return row;
        };
        auto checked = [&](const QString &id) {
            for (int i = 0; i < browser->topLevelItemCount(); ++i)
                if (browser->topLevelItem(i)->data(0, Qt::UserRole).toString() == id)
                    return browser->topLevelItem(i)->checkState(0) == Qt::Checked;
            return false;
        };
        auto saved = [&](const QString &document) {
            QSettings settings(s.root.filePath("settings.ini"), QSettings::IniFormat);
            return settings.value("display/" + document).toString();
        };
        auto document = s.client->state().activeDocument;
        QVERIFY(s.idle());
        auto revision = s.client->state().revision;
        QVERIFY(saved(document).isEmpty());
        QVERIFY(menuFor(tree, child(part(), "Sketch1"), "Hide").contains("Hide"));
        QVERIFY(waitFor([&] { return viewport->displayedSketchSegments().isEmpty(); }, 3000));
        QVERIFY(!checked("principal/XY"));
        QVERIFY(menuFor(tree, child(part(), "Front Plane"), "Show").contains("Show"));
        QVERIFY(waitFor([&] { return checked("principal/XY"); }, 3000));
        QVERIFY(s.idle());
        QCOMPARE(s.client->state().revision, revision);
        // Only the choices that differ from the defaults are stored.
        auto stored = saved(document);
        QVERIFY2(stored.contains("principal/XY") && stored.contains("sketches") &&
                     !stored.contains("principal/YZ"),
                 qPrintable(stored));
        QTemporaryDir files(QDir::tempPath() + "/cad-module9-parity-saved-XXXXXX");
        QVERIFY(files.isValid());
        {
            QFile marker(files.filePath(".cad-test-root"));
            QVERIFY(marker.open(QIODevice::WriteOnly));
            marker.write("disposable\n");
        }
        auto path = files.filePath("display.cadproj");
        s.client->saveProject(path);
        QVERIFY2(waitFor([&] { return !s.client->outstanding() && QFileInfo::exists(path); }),
                 qPrintable(s.client->state().message));
        s.client->closeProject();
        QVERIFY(
            waitFor([&] { return !s.client->outstanding() && !s.client->state().projectOpen; }));

        // A new session opens the saved project with the same choices.
        s.window.reset();
        QVERIFY(s.launch());
        tree = s.window->findChild<QTreeWidget *>("modelTree");
        viewport = s.window->findChild<Viewport *>();
        browser = s.window->findChild<QTreeWidget *>("datumBrowser");
        s.client->openProject(path, "Saved");
        QVERIFY(waitFor([&] {
            return !s.client->outstanding() && s.client->state().projectOpen &&
                   s.client->state().activeDocument == document;
        }));
        QVERIFY(waitFor([&] { return checked("principal/XY"); }, 5000));
        QVERIFY(s.idle());
        QVERIFY(viewport->displayedSketchSegments().isEmpty());
        QVERIFY(menuFor(tree, child(part(), "Sketch1")).contains("Show"));
        QVERIFY(menuFor(tree, child(part(), "Front Plane")).contains("Hide"));
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR") && viewport->context() &&
            viewport->context()->isValid()) {
            s.window->command("view.Isometric")->trigger();
            QTest::qWait(100);
            QVERIFY(viewport->grabFramebuffer().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                                     "/parity-hide-show-kept.png"));
        }
        // Back to the defaults: the sketch is drawn again and the entry is removed.
        QVERIFY(menuFor(tree, child(part(), "Sketch1"), "Show").contains("Show"));
        QVERIFY(waitFor([&] { return !viewport->displayedSketchSegments().isEmpty(); }, 3000));
        QVERIFY(menuFor(tree, child(part(), "Front Plane"), "Hide").contains("Hide"));
        QVERIFY(waitFor([&] { return !checked("principal/XY"); }, 3000));
        QVERIFY2(saved(document).isEmpty(), qPrintable(saved(document)));
    }
    // SP-O: sketch curves hidden behind the part are not picked, as they are not drawn.
    // Curves lying on a visible face are picked.
    void sketchPickingOcclusion() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        auto *viewport = s.window->findChild<Viewport *>();
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY2(acceptCommand(s, "extrude"), qPrintable(s.client->state().message));
        // A second sketch on the Front Plane, inside the profile, that no feature absorbs.
        QVERIFY(rectangleOnFront(s, {.02, .01}, {.04, .03}));
        QVERIFY(waitFor([&] { return s.idle() && s.client->mesh(); }, 10000));
        auto *part = partRow(tree);
        part->setExpanded(true);
        QVERIFY(child(part, "Sketch2"));
        auto sketch = child(part, "Sketch2")->data(0, Qt::UserRole + 3).toString();
        QVERIFY(waitFor([&] { return !viewport->displayedSketchSegments().isEmpty(); }, 3000));
        // The boss grows along +Z or -Z from the Front Plane; Sketch2 lies on its z = 0 face.
        auto mesh = s.client->mesh();
        bool forward = mesh->maximum.z() > -mesh->minimum.z();
        QVector3D edge(30, 10, 0); // middle of Sketch2's bottom edge, mm
        auto pickFrom = [&](bool front) {
            if (front)
                s.window->command("view.Front")->trigger();
            else {
                sketch::Frame back; // looks along +Z
                back.u = {-1, 0, 0};
                back.v = {0, 1, 0};
                viewport->normalTo(back);
            }
            QTest::qWait(50);
            auto at = viewport->project(edge);
            return viewport->rect().contains(at.toPoint()) ? viewport->pickSketch(at)
                                                           : QString("off screen");
        };
        // Seen from the side the boss grew toward, Sketch2 is behind the part.
        QCOMPARE(pickFrom(forward), QString());
        // Seen from the other side it lies on the visible face.
        QCOMPARE(pickFrom(!forward), sketch);
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR") && viewport->context() &&
            viewport->context()->isValid())
            QVERIFY(viewport->grabFramebuffer().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                                     "/parity-sketch-occlusion.png"));
        // A click where the hidden curve is selects the face in front of it.
        pickFrom(forward);
        tree->clearSelection();
        QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier,
                          viewport->project(edge).toPoint());
        QVERIFY(viewport->highlightedSketch().isEmpty());
        QVERIFY(waitFor([&] { return s.client->state().selection.kind == "Face"; }, 3000));
    }
    // SP-P: history (Module 5) features get the same SolidWorks Suppress, Unsuppress and
    // Delete with parents and children as modeling features (SP-J).
    void historyFeatureParentChild() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        // Base, Cut and Hole on the base; Hole X and Hole Y pattern the hole; Hole XY
        // patterns Hole X. In the history engine every feature that changes a body also
        // depends on the previous change of that body, so Hole Y follows Hole X and Hole XY
        // follows Hole Y.
        fixture4::B1 b;
        s.client->projectCommand("SetSketches", fields({{"sketches", b.sketches()}}));
        QVERIFY(s.idle());
        s.client->projectCommand("SetFeatures", fields({{"features", b.features()}}));
        QVERIFY(waitFor([&] { return s.idle() && s.client->mesh(); }, 30000));
        auto row = [&](QString name) {
            auto *part = partRow(tree);
            part->setExpanded(true);
            return child(part, name);
        };
        // Stored history: feature names, with * for suppressed ones.
        auto states = [&] {
            QStringList out;
            for (auto v : s.document().value("features").toArray())
                out.append(v.toMap().value("name").toString() +
                           (v.toMap().value("suppressed").toBool() ? "*" : ""));
            return out.join(", ");
        };
        // Each change rebuilds without errors (the part is not stale).
        auto settled = [&](QString expected) {
            return waitFor(
                [&] { return s.idle() && states() == expected && !s.client->state().stale; },
                30000);
        };
        // The hole's stored name equals its kind, so the tree numbers it.
        QVERIFY2(row("Hole1"), qPrintable(visibleChildren(partRow(tree)).join(", ")));
        QCOMPARE(row("Hole1")->data(0, Qt::UserRole + 8).toString(), QString("Feature"));
        auto menu = menuFor(tree, row("Hole1"));
        QVERIFY2(menu.contains("Suppress") && menu.contains("Delete...") &&
                     menu.contains("Rename..."),
                 qPrintable(menu.join(", ")));

        // Suppress takes the patterns built on the hole along.
        QVERIFY(menuFor(tree, row("Hole1"), "Suppress").contains("Suppress"));
        QVERIFY2(settled("Base, Cut, Hole*, Hole X*, Hole Y*, Hole XY*"), qPrintable(states()));
        QVERIFY(row("Hole XY")->toolTip(0).endsWith("(suppressed)"));
        // Unsuppressing Hole X brings back the hole it patterns; its dependents stay
        // suppressed.
        menu = menuFor(tree, row("Hole X"));
        QVERIFY2(menu.contains("Unsuppress") && menu.contains("Unsuppress with Dependents"),
                 qPrintable(menu.join(", ")));
        QVERIFY(menuFor(tree, row("Hole X"), "Unsuppress").contains("Unsuppress"));
        QVERIFY2(settled("Base, Cut, Hole, Hole X, Hole Y*, Hole XY*"), qPrintable(states()));
        // Unsuppress with Dependents on Hole Y also restores Hole XY.
        QVERIFY(menuFor(tree, row("Hole Y"), "Unsuppress with Dependents")
                    .contains("Unsuppress with Dependents"));
        QVERIFY2(settled("Base, Cut, Hole, Hole X, Hole Y, Hole XY"), qPrintable(states()));

        // Confirm Delete lists dependents; `answer` sets its options.
        QString deleteText;
        std::function<void(QDialog *)> answer;
        QTimer confirm;
        confirm.setInterval(20);
        QObject::connect(&confirm, &QTimer::timeout, [&] {
            if (auto *box = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                if (box->objectName() == "confirmDeleteFeature") {
                    confirm.stop();
                    deleteText = box->findChild<QLabel *>("deleteItems")->text();
                    answer(box);
                    box->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Yes)->click();
                }
        });
        // Without its child, deleting Hole Y is refused and nothing changes.
        auto revision = s.client->state().revision;
        bool childOffered = false;
        answer = [&](QDialog *box) {
            auto *children = box->findChild<QCheckBox *>("deleteChildFeatures");
            childOffered = children->isEnabled() && children->isChecked();
            if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR"))
                QVERIFY(box->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                         "/parity-history-delete.png"));
            children->setChecked(false);
        };
        confirm.start();
        QVERIFY(menuFor(tree, row("Hole Y"), "Delete...").contains("Delete..."));
        QVERIFY2(childOffered && deleteText.contains("Dependent features: Hole XY"),
                 qPrintable(deleteText));
        QMessageBox *failure = nullptr;
        QVERIFY(waitFor(
            [&] { return (failure = s.window->findChild<QMessageBox *>("intentChangeFailed")); },
            15000));
        QVERIFY2(failure->text().startsWith("Cannot delete Hole Y"), qPrintable(failure->text()));
        failure->close();
        QVERIFY(s.idle());
        QCOMPARE(s.client->state().revision, revision);
        // With Delete child features, Hole Y and Hole XY go; Undo restores them.
        answer = [](QDialog *) {};
        confirm.start();
        QVERIFY(menuFor(tree, row("Hole Y"), "Delete...").contains("Delete..."));
        QVERIFY2(settled("Base, Cut, Hole, Hole X"), qPrintable(states()));
        QVERIFY(!row("Hole Y") && !row("Hole XY"));
        s.window->command("undo")->trigger();
        QVERIFY2(settled("Base, Cut, Hole, Hole X, Hole Y, Hole XY"), qPrintable(states()));
    }
    // SP-Q: Suppress for sketches from the FeatureManager. A sketch's features are
    // suppressed with it, Unsuppress on a feature brings its sketch back, and suppressed
    // sketches are not drawn.
    void suppressSketches() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        auto *viewport = s.window->findChild<Viewport *>();
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY2(acceptCommand(s, "extrude"), qPrintable(s.client->state().message));
        // A second sketch that no feature uses; it is the only one drawn.
        QVERIFY(rectangleOnFront(s, {.02, .01}, {.04, .03}));
        auto faces = [&] { return s.client->mesh() ? s.client->mesh()->faceIds.size() : 0; };
        QVERIFY(waitFor([&] { return s.idle() && faces() == 6; }, 10000));
        QVERIFY(waitFor([&] { return !viewport->displayedSketchSegments().isEmpty(); }, 3000));
        auto row = [&](QString name) {
            auto *part = partRow(tree);
            part->setExpanded(true);
            return child(part, name);
        };
        auto profile = [&] {
            auto *boss = row("Boss-Extrude1");
            return boss && boss->childCount() == 1 ? boss->child(0) : nullptr;
        };
        auto suppressed = [](QTreeWidgetItem *item) {
            return item && item->toolTip(0).endsWith("(suppressed)");
        };
        auto menu = menuFor(tree, row("Sketch2"));
        QVERIFY2(menu.contains("Suppress") && !menu.contains("Unsuppress"),
                 qPrintable(menu.join(", ")));

        // Suppress the unused sketch: greyed in the tree, no longer drawn, part unchanged.
        auto revision = s.client->state().revision;
        QVERIFY(menuFor(tree, row("Sketch2"), "Suppress").contains("Suppress"));
        QVERIFY2(waitFor([&] { return s.idle() && suppressed(row("Sketch2")); }, 15000),
                 qPrintable(s.client->state().message));
        QCOMPARE(s.client->state().revision, revision + 1);
        QVERIFY(waitFor([&] { return viewport->displayedSketchSegments().isEmpty(); }, 3000));
        QCOMPARE(faces(), 6);
        menu = menuFor(tree, row("Sketch2"));
        QVERIFY2(menu.contains("Unsuppress") && menu.contains("Unsuppress with Dependents") &&
                     menu.contains("Edit Sketch (disabled)") && !menu.contains("Hide") &&
                     !menu.contains("Show"),
                 qPrintable(menu.join(", ")));

        // Suppress the boss's profile sketch: the boss goes with it.
        QVERIFY(menuFor(tree, profile(), "Suppress").contains("Suppress"));
        QVERIFY2(waitFor([&] { return s.idle() && suppressed(row("Boss-Extrude1")); }, 15000),
                 qPrintable(s.client->state().message));
        QVERIFY(suppressed(profile()) && faces() == 0);
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            s.window->command("view.Isometric")->trigger();
            QTest::qWait(300);
            QVERIFY(s.window->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                          "/parity-sketch-suppressed.png"));
        }
        // Unsuppressing the boss brings back the sketch it needs; Sketch2 stays suppressed.
        QVERIFY(menuFor(tree, row("Boss-Extrude1"), "Unsuppress").contains("Unsuppress"));
        QVERIFY(waitFor([&] { return s.idle() && faces() == 6; }, 15000));
        QVERIFY(!suppressed(row("Boss-Extrude1")) && !suppressed(profile()) &&
                suppressed(row("Sketch2")));
        // Unsuppress Sketch2: drawn again. Undo suppresses it again.
        QVERIFY(menuFor(tree, row("Sketch2"), "Unsuppress").contains("Unsuppress"));
        QVERIFY(waitFor([&] { return s.idle() && !suppressed(row("Sketch2")); }, 15000));
        QVERIFY(waitFor([&] { return !viewport->displayedSketchSegments().isEmpty(); }, 3000));
        s.window->command("undo")->trigger();
        QVERIFY(waitFor([&] { return s.idle() && suppressed(row("Sketch2")); }, 15000));
        QVERIFY(waitFor([&] { return viewport->displayedSketchSegments().isEmpty(); }, 3000));
    }
    // SP-R: the rollback bar goes above sketches as well as features. Rows below it are
    // greyed, not rebuilt and not drawn; a sketch made while the bar is up goes above it.
    void rollbackSketches() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        auto *viewport = s.window->findChild<Viewport *>();
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY2(acceptCommand(s, "extrude"), qPrintable(s.client->state().message));
        QVERIFY(rectangleOnFront(s, {.02, .01}, {.04, .03}));
        auto faces = [&] { return s.client->mesh() ? s.client->mesh()->faceIds.size() : 0; };
        QVERIFY(waitFor([&] { return s.idle() && faces() == 6; }, 10000));
        auto part = [&] {
            auto *row = partRow(tree);
            row->setExpanded(true);
            return row;
        };
        // History rows and the bar in tree order; rolled-back rows end with '*'.
        auto rows = [&] {
            QStringList out;
            auto *p = part();
            for (int i = 0; i < p->childCount(); ++i) {
                auto *row = p->child(i);
                auto role = row->data(0, Qt::UserRole + 8).toString();
                if (role == "RollbackBar")
                    out.append("|");
                else if (role == "Intent" || role == "Sketch")
                    out.append(row->text(0) +
                               (row->toolTip(0).contains("(rolled back)") ? "*" : ""));
            }
            return out;
        };
        auto bar = [&]() -> QTreeWidgetItem * {
            auto *p = part();
            for (int i = 0; i < p->childCount(); ++i)
                if (p->child(i)->data(0, Qt::UserRole + 8).toString() == "RollbackBar")
                    return p->child(i);
            return nullptr;
        };
        auto settle = [&](QStringList expected) {
            return waitFor([&] { return s.idle() && rows() == expected; }, 15000);
        };
        QCOMPARE(rows(), (QStringList{"Boss-Extrude1", "Sketch2", "|"}));
        QVERIFY(!viewport->displayedSketchSegments().isEmpty());

        // Rollback on the sketch: it goes below the bar and is no longer drawn.
        auto menu = menuFor(tree, child(part(), "Sketch2"), "Rollback");
        QVERIFY2(menu.contains("Rollback"), qPrintable(menu.join(", ")));
        QVERIFY2(settle({"Boss-Extrude1", "|", "Sketch2*"}), qPrintable(rows().join(" ")));
        QVERIFY(waitFor([&] { return viewport->displayedSketchSegments().isEmpty(); }, 3000));
        QCOMPARE(faces(), 6);
        menu = menuFor(tree, child(part(), "Sketch2"));
        QVERIFY2(menu.contains("Edit Sketch (disabled)"), qPrintable(menu.join(", ")));
        // Rollback on the boss: the part is empty.
        QVERIFY(menuFor(tree, child(part(), "Boss-Extrude1"), "Rollback").contains("Rollback"));
        QVERIFY2(settle({"|", "Boss-Extrude1*", "Sketch2*"}), qPrintable(rows().join(" ")));
        QVERIFY(waitFor([&] { return s.idle() && faces() == 0; }, 10000));
        // Roll Forward rebuilds the boss only.
        QVERIFY(menuFor(tree, bar(), "Roll Forward").contains("Roll Forward"));
        QVERIFY2(settle({"Boss-Extrude1", "|", "Sketch2*"}), qPrintable(rows().join(" ")));
        QVERIFY(waitFor([&] { return s.idle() && faces() == 6; }, 10000));

        // A sketch made now goes above the bar and is drawn.
        QVERIFY(rectangleOnFront(s, {.045, .01}, {.055, .03}));
        QVERIFY2(settle({"Boss-Extrude1", "Sketch3", "|", "Sketch2*"}),
                 qPrintable(rows().join(" ")));
        QVERIFY(waitFor([&] { return !viewport->displayedSketchSegments().isEmpty(); }, 3000));
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            s.window->command("view.Isometric")->trigger();
            QTest::qWait(300);
            QVERIFY(s.window->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                          "/parity-rollback-sketches.png"));
        }
        // Roll to End: unused sketches follow the features in creation order.
        QVERIFY(menuFor(tree, bar(), "Roll to End").contains("Roll to End"));
        QVERIFY2(settle({"Boss-Extrude1", "Sketch2", "Sketch3", "|"}),
                 qPrintable(rows().join(" ")));
        // Dragging the bar above Sketch2 rolls back both sketches; Undo rolls forward again.
        auto rect = tree->visualItemRect(child(part(), "Sketch2"));
        auto from = tree->visualItemRect(bar()).center();
        QPoint to(rect.center().x(), rect.top() + 2);
        QTest::mousePress(tree->viewport(), Qt::LeftButton, {}, from);
        QTest::mouseMove(tree->viewport(), to);
        QTest::mouseRelease(tree->viewport(), Qt::LeftButton, {}, to);
        QVERIFY2(settle({"Boss-Extrude1", "|", "Sketch2*", "Sketch3*"}),
                 qPrintable(rows().join(" ")));
        QVERIFY(waitFor([&] { return viewport->displayedSketchSegments().isEmpty(); }, 3000));
        s.window->command("undo")->trigger();
        QVERIFY2(settle({"Boss-Extrude1", "Sketch2", "Sketch3", "|"}),
                 qPrintable(rows().join(" ")));
    }
    // SP-S: the view rotates while sketching, as in SolidWorks: middle-drag, Alt+left drag,
    // arrow keys and the standard views. Normal To returns to the plane. The 3D view follows
    // the sketch camera, and geometry is drawn and placed on the plane under the cursor.
    void rotateWhileSketching() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        auto *viewport = s.window->findChild<Viewport *>();
        auto *sketchPanel = s.window->findChild<SketchPanel *>();
        auto *canvas = sketchPanel->canvas();
        QVERIFY(rectangleOnFront(s, {0, 0}, {.06, .04}));
        QVERIFY2(acceptCommand(s, "extrude"), qPrintable(s.client->state().message));
        auto *part = partRow(tree);
        part->setExpanded(true);
        menuFor(tree, child(part, "Front Plane"), "Sketch");
        QVERIFY(waitFor([&] { return sketchPanel->active() && canvas->isVisible(); }, 5000));
        QVERIFY(canvas->normalToPlane());
        // A plane point is drawn by the canvas where the 3D view projects it.
        auto agrees = [&](sketch::Vec2 local) {
            auto w = canvas->viewFrame().world(local);
            auto projected = viewport->project(QVector3D(w[0], w[1], w[2]) * 1000.f);
            auto drawn = canvas->mapTo(viewport, canvas->screen(local));
            return (projected - drawn).manhattanLength() < 2;
        };
        auto registered = [&] {
            return agrees({0, 0}) && agrees({.06, .04}) && agrees({-.03, .05});
        };
        // Depth along the plane normal shows only in a rotated view.
        auto depthShown = [&] {
            return (viewport->project({0, 0, 0}) - viewport->project({0, 0, 10}))
                       .manhattanLength() > 2;
        };
        QVERIFY(waitFor(registered, 3000));
        QVERIFY(!depthShown());
        auto drag = [&](Qt::MouseButton button, Qt::KeyboardModifiers mods, QPoint a, QPoint b) {
            QTest::mousePress(canvas, button, mods, a);
            QMouseEvent move(QEvent::MouseMove, QPointF(b), canvas->mapToGlobal(QPointF(b)),
                             Qt::NoButton, button, mods);
            QApplication::sendEvent(canvas, &move);
            QTest::mouseRelease(canvas, button, mods, b);
        };
        QPoint middle(canvas->width() / 2, canvas->height() / 2);

        // Middle-drag rotates, as over the 3D view.
        drag(Qt::MiddleButton, Qt::NoModifier, middle, middle + QPoint(60, -40));
        QVERIFY(!canvas->normalToPlane());
        QVERIFY(waitFor([&] { return registered() && depthShown(); }, 3000));
        // An arrow key turns the view 15 degrees.
        auto right = canvas->cameraFrame().u;
        QTest::keyClick(canvas, Qt::Key_Right);
        auto turned = canvas->cameraFrame().u;
        double cosine = right[0] * turned[0] + right[1] * turned[1] + right[2] * turned[2];
        QVERIFY2(std::abs(cosine - std::cos(15 * 3.14159265358979 / 180)) < 1e-9,
                 qPrintable(QString::number(cosine, 'g', 12)));
        QVERIFY(waitFor(registered, 3000));

        // Sketching in the rotated view: a click places geometry on the plane point under
        // the cursor, which the 3D view shows at the cursor.
        QPoint first = middle + QPoint(-90, -50), second = middle + QPoint(70, 60);
        for (auto px : {first, second}) {
            auto at = canvas->local(px);
            QVERIFY((canvas->screen(at) - QPointF(px)).manhattanLength() < 1e-6);
            QVERIFY(agrees(at));
        }
        auto a = canvas->snapPoint(canvas->local(first));
        auto b = canvas->snapPoint(canvas->local(second));
        s.window->command("sketch.tool.Rectangle")->trigger();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, first);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, second);
        QVERIFY(s.idle());
        // A circle is seen as an ellipse and is still picked on its rim.
        QPoint centerPx = middle + QPoint(-200, 120), rimPx = centerPx + QPoint(40, 0);
        auto center = canvas->snapPoint(canvas->local(centerPx));
        auto rim = canvas->snapPoint(canvas->local(rimPx));
        s.window->command("sketch.tool.Circle")->trigger();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, centerPx);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, rimPx);
        QVERIFY(s.idle());
        double radius = sketch::length(center, rim);
        s.window->command("sketch.tool.Select / drag")->trigger();
        QVERIFY(!canvas->pick(canvas->screen({center.x, center.y + radius})).isEmpty());
        QVERIFY(!canvas->pick(canvas->screen({(a.x + b.x) / 2, a.y})).isEmpty());
        QVERIFY(canvas->pick(canvas->screen({(a.x + b.x) / 2, (a.y + b.y) / 2})).isEmpty());

        // Alt+left drag rotates without sketching; Ctrl+middle pans without rotating.
        s.window->command("sketch.tool.Rectangle")->trigger();
        auto before = canvas->cameraFrame();
        drag(Qt::LeftButton, Qt::AltModifier, middle, middle + QPoint(-30, 20));
        QVERIFY(canvas->cameraFrame().u != before.u);
        QVERIFY(!canvas->cancelPointerInput());
        auto rows = canvas->cameraFrame();
        auto centre = canvas->viewCenter();
        drag(Qt::MiddleButton, Qt::ControlModifier, middle, middle + QPoint(40, 30));
        QVERIFY(canvas->cameraFrame().u == rows.u && canvas->cameraFrame().v == rows.v);
        QVERIFY(canvas->viewCenter().x != centre.x || canvas->viewCenter().y != centre.y);
        QVERIFY(waitFor(registered, 3000));

        // Standard views orient the sketch view; Front on a Front Plane sketch is Normal To.
        auto *isometric = s.window->command("view.Isometric");
        QVERIFY(waitFor([&] { return isometric->isEnabled(); }, 3000));
        isometric->trigger();
        auto iso = Viewport::standardAxes("Isometric");
        auto u = canvas->cameraFrame().u;
        QVERIFY((QVector3D(u[0], u[1], u[2]) - iso.first).length() < 1e-6);
        QVERIFY(waitFor([&] { return registered() && depthShown(); }, 3000));
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            QTest::qWait(200);
            auto image = viewport->grabFramebuffer();
            image.setDevicePixelRatio(1);
            {
                QPainter painter(&image);
                painter.scale(image.width() / double(viewport->width()),
                              image.height() / double(viewport->height()));
                canvas->render(&painter, canvas->mapTo(viewport, QPoint(0, 0)), QRegion(),
                               QWidget::DrawChildren);
            }
            QVERIFY(image.save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                               "/parity-sketch-rotated.png"));
        }
        s.window->command("view.Front")->trigger();
        QVERIFY(canvas->normalToPlane());
        isometric->trigger();
        QVERIFY(!canvas->normalToPlane());
        // Ctrl+8 (Normal To) returns to the sketch plane.
        auto *normal = s.window->command("view.normalTo");
        QVERIFY(waitFor([&] { return normal->isEnabled(); }, 3000));
        QCOMPARE(normal->shortcut(), QKeySequence("Ctrl+8"));
        normal->trigger();
        QVERIFY(canvas->normalToPlane());
        QVERIFY(waitFor([&] { return registered() && !depthShown(); }, 3000));

        // The geometry drawn in the rotated view lies where it was clicked on the plane.
        QVERIFY(canvas->normalToPlane());
        canvas->rotateView(30, 20);
        s.window->command("sketch.finish")->trigger();
        QVERIFY(waitFor([&] { return !sketchPanel->active() && !s.client->outstanding(); }, 10000));
        auto stored = sketch::parse(model::editableSupports(s.document()).sketches);
        QCOMPARE(int(stored.size()), 2);
        auto has = [&](sketch::Vec2 q) {
            return std::any_of(stored[1].entities.begin(), stored[1].entities.end(),
                               [&](const sketch::Entity &e) {
                                   return e.kind == "Point" && sketch::length(e.point, q) < 1e-9;
                               });
        };
        QVERIFY(has(a) && has(b) && has({a.x, b.y}) && has(center));
        QVERIFY(std::any_of(stored[1].entities.begin(), stored[1].entities.end(),
                            [&](const sketch::Entity &e) {
                                return e.kind == "Circle" && std::abs(e.radius - radius) < 1e-9;
                            }));
        // Editing the sketch again starts Normal To its plane.
        part = partRow(tree);
        part->setExpanded(true);
        // Selecting the row starts worker work; Edit Sketch waits for it, not ignored.
        menuFor(tree, child(part, "Sketch2"), "Edit Sketch");
        QVERIFY(waitFor([&] { return sketchPanel->active() && canvas->isVisible(); }, 5000));
        QVERIFY(canvas->normalToPlane());
        QVERIFY(waitFor([&] { return registered() && !depthShown(); }, 3000));
        sketchPanel->discard();
        QVERIFY(s.idle());
    }
    // SP-F: the SolidWorks workflow through UI actions only: sketch on Front Plane,
    // Extruded Boss/Base, sketch again, Extruded Cut. No model records are injected.
    void solidWorksWorkflow() {
        Session s;
        QVERIFY(s.start());
        auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
        auto *sketchPanel = s.window->findChild<SketchPanel *>();
        auto *featurePanel = s.window->findChild<FeaturePanel *>();
        auto *viewport = s.window->findChild<Viewport *>();
        auto *canvas = sketchPanel->canvas();
        auto sketchOnFront = [&](sketch::Vec2 a, sketch::Vec2 b) {
            return rectangleOnFront(s, a, b);
        };
        auto acceptFeature = [&](const char *command, bool enterKey = false) {
            s.window->command(command)->trigger();
            if (!waitFor([&] { return featurePanel->active(); }, 5000))
                return false;
            auto *ok = featurePanel->findChild<QPushButton *>("acceptFeatureButton");
            // The preview arrives without pressing Update preview, as in SolidWorks.
            if (!waitFor([&] { return ok->isEnabled(); }, 15000))
                return false;
            if (enterKey) // Enter accepts the PropertyManager, like OK.
                QTest::keyClick(featurePanel->findChild<QLineEdit *>("featureName"),
                                Qt::Key_Return);
            else
                ok->click();
            return waitFor([&] { return !featurePanel->active() && !s.client->outstanding(); },
                           15000);
        };

        QVERIFY(sketchOnFront({0, 0}, {.06, .04}));
        QVERIFY2(acceptFeature("extrude"), qPrintable(s.client->state().message));
        QVERIFY(waitFor([&] { return bool(s.client->mesh()); }));
        auto *part = partRow(tree);
        part->setExpanded(true);
        auto *boss = child(part, "Boss-Extrude1");
        QVERIFY(boss && boss->childCount() == 1 && boss->child(0)->text(0) == "Sketch1");
        // OK returns to the FeatureManager design tree.
        QCOMPARE(s.window->findChild<QTabWidget *>("managerTabs")->currentIndex(), 0);
        QCOMPARE(s.client->mesh()->faceIds.size(), qsizetype(6));
        s.window->command("view.Isometric")->trigger();
        QTest::qWait(100);
        QVERIFY(viewport->isVisible() && !canvas->isVisible());
        // Framebuffer evidence needs OpenGL: required natively, impossible offscreen.
        bool rendered = viewport->context() && viewport->context()->isValid();
        QVERIFY2(rendered || !qEnvironmentVariableIsSet("CAD_NATIVE_TEST"),
                 "A native run must render the 3D viewport");
        if (!rendered)
            qInfo("No OpenGL on this platform; run natively for the framebuffer check");
        auto bossCoverage = rendered ? partCoverage(viewport) : 1.;
        QVERIFY2(bossCoverage > .03, qPrintable(QString::number(bossCoverage)));

        QVERIFY(sketchOnFront({.02, .01}, {.04, .03}));
        QVERIFY2(acceptFeature("extrude.cut", true), qPrintable(s.client->state().message));
        part = partRow(tree);
        part->setExpanded(true);
        auto *cut = child(part, "Cut-Extrude1");
        QVERIFY(cut && cut->childCount() == 1 && cut->child(0)->text(0) == "Sketch2");
        // A rectangular pocket or window adds faces to the box.
        QVERIFY(waitFor([&] { return s.client->mesh()->faceIds.size() > 6; }, 10000));
        s.window->command("view.Isometric")->trigger();
        QTest::qWait(100);
        QVERIFY2(!rendered || partCoverage(viewport) > .03,
                 "The finished part must be visible in 3D");
        if (qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR")) {
            QVERIFY(viewport->grabFramebuffer().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                                     "/parity-workflow.png"));
            QVERIFY(s.window->grab().save(qEnvironmentVariable("CAD_ARTIFACT_DIR") +
                                          "/parity-workflow-window.png"));
        }
    }
};
int main(int argc, char **argv) {
    // Match apps/desktop/main.cpp: the viewport requires an OpenGL 3.3 core context.
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    ParityWorkspace tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "workspace.moc"
