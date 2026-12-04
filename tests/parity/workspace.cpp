// SolidWorks-parity workspace checks against a real worker in a marked disposable root.
#include "../core_modeling/ModelingFixture.hpp"
#include "FeaturePanel.hpp"
#include "MainWindow.hpp"
#include "SketchPanel.hpp"
#include "model/SupportEditing.hpp"
#include "render/Viewport.hpp"
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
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
        if (!waitFor([&] { return client->ready() && !client->outstanding(); }))
            return false;
        client->newProject("Part", "Bracket", "mm");
        return waitFor(
            [&] { return !client->outstanding() && !client->state().activeDocument.isEmpty(); });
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
QStringList visibleChildren(QTreeWidgetItem *item) {
    QStringList names;
    for (int i = 0; i < item->childCount(); ++i)
        if (!item->child(i)->isHidden())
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
    QTimer::singleShot(50, [&] {
        if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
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
    tree->scrollToItem(item);
    emit tree->customContextMenuRequested(tree->visualItemRect(item).center());
    QTest::qWait(80);
    return texts;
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
        auto *bossRow = child(part, "Boss-Extrude1");
        QVERIFY(bossRow && bossRow->childCount() == 1);
        QCOMPARE(bossRow->child(0)->text(0), QString("Sketch1"));
        QCOMPARE(child(part, "Cut-Extrude1")->child(0)->text(0), QString("Sketch2"));
        QCOMPARE(child(part, "Front Plane")->data(0, Qt::UserRole + 4).toString(), QString("XY"));
        QCOMPARE(child(part, "Top Plane")->data(0, Qt::UserRole + 4).toString(), QString("XZ"));
        QCOMPARE(child(part, "Right Plane")->data(0, Qt::UserRole + 4).toString(), QString("YZ"));

        auto planeMenu = menuFor(tree, child(part, "Top Plane"));
        QVERIFY2(planeMenu.contains("Sketch"), qPrintable(planeMenu.join(", ")));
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
        featurePanel->discard();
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
