#include "../support/modal.hpp"
#include "MainWindow.hpp"
#include "SketchPanel.hpp"
#include "protocol/Client.hpp"
#include "render/SketchView.hpp"
#include "render/Viewport.hpp"
#include <QActionGroup>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QNativeGestureEvent>
#include <QScrollArea>
#include <QSettings>
#include <QSignalSpy>
#include <QSurfaceFormat>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QWheelEvent>
using namespace cad;
namespace {
bool wait(std::function<bool()> f) {
    QElapsedTimer t;
    t.start();
    while (!f() && t.elapsed() < 12000)
        QTest::qWait(5);
    return f();
}
void mark(QString path) {
    QFile f(path + "/.cad-test-root");
    if (!f.open(QIODevice::WriteOnly))
        qFatal("No disposable marker");
    f.write("disposable\n");
}
QToolButton *button(MainWindow &w, QString id) {
    for (auto *b : w.findChildren<QToolButton *>())
        if (b->defaultAction() == w.command(id) && b->isVisible())
            return b;
    return nullptr;
}
QCborMap part(Client &c) {
    for (auto item : c.state().documentRecords) {
        auto d = item.toMap();
        if (d.value("type").toString() == "Part")
            return d;
    }
    return {};
}
} // namespace
class Workspace : public QObject {
    Q_OBJECT
  private slots:
    void layout() {
        exercise(false);
    }
    // SolidWorks line chains: Esc, double-click, End chain, click-drag and the A key.
    void lineChain() {
        QTemporaryDir root(QDir::tempPath() + "/cad-module4-chain-XXXXXX");
        QVERIFY(root.isValid());
        mark(root.path());
        auto prefs = root.filePath("settings.ini");
        QSettings settings(prefs, QSettings::IniFormat);
        settings.setValue("startup/offerRecovery", false);
        settings.sync();
        MainWindow w(prefs, nullptr, root.path());
        w.show();
        w.raise();
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        auto *c = w.workerClient();
        QVERIFY(wait([&] { return c->ready(); }));
        c->newProject("Part", "Line chain regression");
        QVERIFY(wait([&] { return c->state().projectOpen && !c->outstanding(); }));
        w.command("sketch")->trigger();
        auto *panel = w.findChild<SketchPanel *>();
        auto *view = panel->canvas();
        auto *entities = w.findChild<QListWidget *>("sketchEntities");
        auto at = [&](sketch::Vec2 p) { return view->screen(p).toPoint(); };
        auto click = [&](sketch::Vec2 p) {
            QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at(p));
        };
        auto send = [&](QEvent::Type type, sketch::Vec2 p, Qt::MouseButton button,
                        Qt::MouseButtons buttons) {
            QPointF q = view->screen(p);
            QMouseEvent e(type, q, view->mapToGlobal(q), button, buttons, Qt::NoModifier);
            QApplication::sendEvent(view, &e);
        };
        auto move = [&](sketch::Vec2 p) { send(QEvent::MouseMove, p, Qt::NoButton, Qt::NoButton); };
        // Leaving an endpoint and returning to it is the Line to Tangent Arc gesture.
        auto awayAndBack = [&](sketch::Vec2 end) {
            move({end.x + .005, end.y});
            move(end);
        };
        auto settle = [&] {
            QTest::qWait(60);
            QVERIFY(wait([&] { return !c->outstanding(); }));
            QTest::qWait(30);
        };
        // Delivered as a real key press: to whichever widget holds the keyboard.
        auto escape = [&] { QTest::keyClick(w.windowHandle(), Qt::Key_Escape); };
        auto toSelect = [&] {
            for (int i = 0; i < 3 && panel->toolName() != "Select / drag"; ++i)
                QTest::keyClick(view, Qt::Key_Escape);
            QCOMPARE(panel->toolName(), QString("Select / drag"));
        };

        // Creating geometry refreshes the workspace; the keyboard must stay on the canvas,
        // with the manager pane shown or hidden, so that Esc reaches the sketch.
        double y = -.03;
        for (bool hidden : {false, true}) {
            w.findChild<QDockWidget *>("modelDock")->setVisible(!hidden);
            QTest::qWait(50);
            panel->setTool("Line");
            click({-.02, y});
            click({0, y});
            settle();
            QCOMPARE(QApplication::focusWidget(), view);
            int count = entities->count();
            escape(); // Ends the chain; Line stays active.
            QCOMPARE(panel->toolName(), QString("Line"));
            awayAndBack({0, y});
            QCOMPARE(panel->toolName(), QString("Line"));
            QVERIFY(!view->sizingArc());
            click({.02, y + .005}); // Only starts a separate line.
            settle();
            QCOMPARE(entities->count(), count);
            toSelect();
            y += .01;
        }
        w.findChild<QDockWidget *>("modelDock")->show();
        QTest::qWait(50);

        // Esc in a transitioned arc drops the arc and returns to the Line tool.
        panel->setTool("Line");
        click({-.02, y});
        click({0, y});
        settle();
        int count = entities->count();
        awayAndBack({0, y});
        QCOMPARE(panel->toolName(), QString("Tangent Arc"));
        QVERIFY(view->sizingArc());
        QTest::keyClick(view, Qt::Key_Escape);
        QCOMPARE(panel->toolName(), QString("Line"));
        QVERIFY(!view->sizingArc());
        awayAndBack({0, y});
        QCOMPARE(panel->toolName(), QString("Line"));
        QCOMPARE(entities->count(), count);
        toSelect();
        y += .01;

        // A toggles the chain between Line and Tangent Arc without returning to the endpoint.
        panel->setTool("Line");
        click({-.02, y});
        click({0, y});
        settle();
        count = entities->count();
        move({.01, y + .002});
        QTest::keyClick(view, Qt::Key_A);
        QCOMPARE(panel->toolName(), QString("Tangent Arc"));
        QVERIFY(view->sizingArc());
        QTest::keyClick(view, Qt::Key_A);
        QCOMPARE(panel->toolName(), QString("Line"));
        QVERIFY(!view->sizingArc());
        click({.01, y + .002}); // Still chained to the first line: one point and one line.
        settle();
        QCOMPARE(entities->count(), count + 2);
        QTest::keyClick(view, Qt::Key_A);
        QCOMPARE(panel->toolName(), QString("Tangent Arc"));
        move({.02, y + .006});
        click({.02, y + .006}); // The arc completes and the Line chain resumes.
        settle();
        QCOMPARE(panel->toolName(), QString("Line"));
        QVERIFY(entities->count() > count + 2);
        toSelect();
        y += .012;

        // Double-click places the last vertex, ends the chain and keeps the Line tool.
        panel->setTool("Line");
        count = entities->count();
        click({-.02, y});
        send(QEvent::MouseButtonPress, {0, y}, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, {0, y}, Qt::LeftButton, Qt::NoButton);
        send(QEvent::MouseButtonDblClick, {0, y}, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, {0, y}, Qt::LeftButton, Qt::NoButton);
        settle();
        QCOMPARE(entities->count(), count + 3);
        QCOMPARE(panel->toolName(), QString("Line"));
        awayAndBack({0, y});
        QCOMPARE(panel->toolName(), QString("Line"));
        click({.02, y + .004});
        settle();
        QCOMPARE(entities->count(), count + 3);
        toSelect();
        y += .01;

        // Press-drag-release draws one line and does not chain.
        panel->setTool("Line");
        count = entities->count();
        QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, at({-.02, y}));
        send(QEvent::MouseMove, {-.01, y}, Qt::NoButton, Qt::LeftButton);
        QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, at({0, y}));
        settle();
        QCOMPARE(entities->count(), count + 3);
        QCOMPARE(panel->toolName(), QString("Line"));
        awayAndBack({0, y});
        QCOMPARE(panel->toolName(), QString("Line"));
        click({.02, y + .004});
        settle();
        QCOMPARE(entities->count(), count + 3);
        toSelect();
        y += .01;

        // Right-click, End chain: the same as a double-click.
        panel->setTool("Line");
        click({-.02, y});
        click({0, y});
        settle();
        count = entities->count();
        bool offered = false;
        QTimer poll;
        poll.setInterval(5);
        connect(&poll, &QTimer::timeout, this, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu)
                return;
            poll.stop();
            for (auto *action : menu->actions())
                if (action->text() == "End chain" && action->isEnabled()) {
                    offered = true;
                    action->trigger();
                }
            menu->close();
        });
        poll.start();
        QPoint menuAt = at({.01, y + .004});
        QContextMenuEvent context(QContextMenuEvent::Mouse, menuAt, view->mapToGlobal(menuAt));
        QApplication::sendEvent(view, &context);
        poll.stop();
        QVERIFY(offered);
        QCOMPARE(panel->toolName(), QString("Line"));
        awayAndBack({0, y});
        QCOMPARE(panel->toolName(), QString("Line"));
        click({.02, y + .004});
        settle();
        QCOMPARE(entities->count(), count);
        toSelect();
        panel->discard();
    }
    void nativeWorkspace() {
        if (!qEnvironmentVariableIsSet("CAD_NATIVE_TESTS"))
            QSKIP("Blocked: native session required");
        exercise(true);
    }
    void toolSelection() {
        QTemporaryDir root(QDir::tempPath() + "/cad-module4-tools-XXXXXX");
        QVERIFY(root.isValid());
        mark(root.path());
        auto prefs = root.filePath("settings.ini");
        QSettings settings(prefs, QSettings::IniFormat);
        settings.setValue("startup/offerRecovery", false);
        settings.sync();
        MainWindow w(prefs, nullptr, root.path());
        w.show();
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TESTS")) {
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            w.raise();
            w.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&w));
        }
        auto *c = w.workerClient();
        QVERIFY(wait([&] { return c->ready(); }));
        c->newProject("Part", "Tool selection regression");
        QVERIFY(wait([&] { return c->state().projectOpen && !c->outstanding(); }));
        w.command("sketch")->trigger();
        auto *panel = w.findChild<SketchPanel *>();
        auto *view = panel->canvas();
        auto *line = w.command("sketch.tool.Line");
        auto *select = w.command("sketch.tool.Select / drag");
        auto *arc = w.command("sketch.tool.Tangent Arc");
        auto *entities = w.findChild<QListWidget *>("sketchEntities");
        auto *tabs = w.findChild<QTabWidget *>("commandTabs");
        tabs->setCurrentIndex(1);
        auto expectTool = [&](QString name) {
            auto *action = w.command("sketch.tool." + name);
            return panel->toolName() == name && action->isChecked() &&
                   action->actionGroup()->checkedAction() == action;
        };
        auto capture = [&](QString name) {
            auto folder = qEnvironmentVariable("CAD_ARTIFACT_DIR");
            if (!folder.isEmpty())
                QVERIFY(w.grab().save(folder + "/" + name + ".png"));
        };
        QVERIFY(expectTool("Select / drag"));
        auto *lineButton = button(w, "sketch.tool.Line");
        QVERIFY(lineButton);
        QTest::mouseClick(lineButton, Qt::LeftButton);
        QVERIFY(expectTool("Line"));
        capture("line-selected");
        // Clicking the active drawing button must leave drawing mode.
        QTest::mouseClick(lineButton, Qt::LeftButton);
        QVERIFY(expectTool("Select / drag"));
        auto click = [&](sketch::Vec2 p) {
            QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, view->screen(p).toPoint());
        };
        click({-.02, 0});
        click({0, 0});
        QCOMPARE(entities->count(), 0);
        line->trigger();
        click({-.02, 0}); // Cancel a pending line using the same button.
        line->trigger();
        QVERIFY(expectTool("Select / drag"));
        click({.02, .02});
        QCOMPARE(entities->count(), 0);
        for (QString name : {"Circle", "Rectangle", "Select / drag", "Line"}) {
            panel->setTool(name);
            QVERIFY2(expectTool(name), qPrintable(name));
        }
        click({-.02, 0});
        click({0, 0});
        QCOMPARE(entities->count(), 3);
        auto move = [&](sketch::Vec2 p) {
            auto at = view->screen(p);
            QMouseEvent e(QEvent::MouseMove, at, view->mapToGlobal(at), Qt::NoButton, Qt::NoButton,
                          Qt::NoModifier);
            QApplication::sendEvent(view, &e);
        };
        move({.005, 0});
        move({0, 0});
        QVERIFY(expectTool("Tangent Arc"));
        QVERIFY(!line->isChecked());
        QCOMPARE(w.findChild<QToolButton *>("sketchArcFlyout")->defaultAction(), arc);
        capture("inferred-tangent-arc");
        arc->trigger(); // Turning off the inferred arc also stops drawing.
        QVERIFY(expectTool("Select / drag"));
        QVERIFY(!view->sizingArc());
        capture("drawing-stopped");
        click({.02, .02});
        QCOMPARE(entities->count(), 3);
        select->trigger();
        QVERIFY(expectTool("Select / drag"));
        panel->discard();
        panel->setTool("Circle");
        w.command("sketch")->trigger();
        QVERIFY(expectTool("Select / drag"));
        panel->discard();
        c->closeProject();
        QVERIFY(wait([&] { return !c->state().projectOpen && !c->outstanding(); }));
        w.close();
    }

  private:
    void exercise(bool native) {
        QTemporaryDir root(QDir::tempPath() + "/cad-module3-workspace-XXXXXX"),
            files(QDir::tempPath() + "/cad-module3-files-XXXXXX");
        QVERIFY(root.isValid() && files.isValid());
        mark(root.path());
        mark(files.path());
        auto prefs = files.filePath("settings.ini");
        QSettings settings(prefs, QSettings::IniFormat);
        settings.setValue("startup/offerRecovery", false);
        settings.sync();
        MainWindow w(prefs, nullptr, root.path());
        QSignalSpy graphics(w.sceneView(), &Viewport::graphicsFailed);
        w.show();
        if (native) {
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            w.raise();
            w.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&w));
        }
        auto *c = w.workerClient();
        QVERIFY(wait([&] { return c->ready(); }));
        c->newProject("Part", "Workspace bracket");
        QVERIFY(wait([&] { return c->state().projectOpen && !c->outstanding(); }));
        if (native)
            QVERIFY2(graphics.empty(), "Native renderer initialization failed");
        auto *tabs = w.findChild<QTabWidget *>("commandTabs");
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 5);
        QCOMPARE(tabs->tabText(0), QString("Features"));
        QCOMPARE(tabs->tabText(1), QString("Sketch"));
        QCOMPARE(tabs->tabText(2), QString("Evaluate"));
        QCOMPARE(tabs->tabText(3), QString("Assembly"));
        QVERIFY(!tabs->isTabEnabled(3));
        for (auto *bar : {tabs->tabBar(), w.findChild<QTabWidget *>("managerTabs")->tabBar()})
            for (int i = 0; i < bar->count(); ++i) {
                QVERIFY(bar->tabRect(i).width() >=
                        bar->fontMetrics().horizontalAdvance(bar->tabText(i)) + 8);
                QVERIFY(bar->rect().contains(bar->tabRect(i)));
            }
        for (auto id : {"extrude", "revolve", "fillet", "hole", "pattern", "mirror"}) {
            QVERIFY(!w.command(id)->isEnabled());
            QVERIFY(!w.command(id)->property("unavailableReason").toString().isEmpty());
        }
        auto *dock = w.findChild<QDockWidget *>("modelDock");
        QVERIFY(dock);
        QCOMPARE(w.dockWidgetArea(dock), Qt::LeftDockWidgetArea);
        auto *tree = w.findChild<QTreeWidget *>("modelTree");
        QVERIFY(tree->topLevelItem(0)->childCount() >= 4);
        auto partId = part(*c).value("id").toString();
        auto revision = c->state().revision;
        auto *newSketch = button(w, "sketch");
        QVERIFY(newSketch);
        QTest::mouseClick(newSketch, Qt::LeftButton);
        auto *panel = w.findChild<SketchPanel *>();
        auto *view = panel->canvas();
        auto *properties = w.findChild<QWidget *>("sketchPropertyManager");
        QTest::qWait(30);
        QVERIFY(panel->active());
        QCOMPARE(tabs->currentIndex(), 1);
        QCOMPARE(w.findChild<QTabWidget *>("managerTabs")->currentIndex(), 1);
        QVERIFY(properties->mapToGlobal(QPoint(properties->width(), 0)).x() <=
                view->mapToGlobal(QPoint(0, 0)).x());
        auto *circle = button(w, "sketch.tool.Circle");
        QVERIFY(circle);
        QTest::mouseClick(circle, Qt::LeftButton);
        QTest::qWait(20);
        auto firstPixel = view->screen({0, 0}).toPoint();
        auto firstWorld = view->local(firstPixel);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, firstPixel);
        auto beforePan = view->screen({0, 0});
        QPointF at(view->rect().center());
        QWheelEvent pan(at, view->mapToGlobal(at), {30, -20}, {}, Qt::NoButton, Qt::NoModifier,
                        Qt::ScrollUpdate, false);
        QApplication::sendEvent(view, &pan);
        QVERIFY(QLineF(view->screen({0, 0}), beforePan + QPointF(30, -20)).length() < 1e-10);
        auto zoomAnchor = view->local(at);
        QNativeGestureEvent pinch(Qt::ZoomNativeGesture, QPointingDevice::primaryPointingDevice(),
                                  2, at, at, view->mapToGlobal(at), .2, {});
        QApplication::sendEvent(view, &pinch);
        auto zoomAfter = view->local(at);
        QVERIFY(std::abs(zoomAfter.x - zoomAnchor.x) < 1e-12 &&
                std::abs(zoomAfter.y - zoomAnchor.y) < 1e-12);
        auto *resources = w.findChild<QDockWidget *>("resourcesDock");
        resources->toggleViewAction()->trigger();
        QTest::qWait(30);
        QVERIFY(resources->isVisible());
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, view->screen({.006, 0}).toPoint());
        resources->toggleViewAction()->trigger();
        QTest::qWait(30);
        auto *rectangle = button(w, "sketch.tool.Rectangle");
        QVERIFY(rectangle);
        QTest::mouseClick(rectangle, Qt::LeftButton);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier,
                          view->screen({-.02, -.01}).toPoint());
        w.resize(1100, 720);
        QTest::qWait(30);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, view->screen({.02, .01}).toPoint());
        QCOMPARE(w.findChild<QListWidget *>("sketchEntities")->count(), 10);
        QTest::keyClick(view, Qt::Key_Escape);
        QVERIFY(panel->active());
        QCOMPARE(panel->toolName(), QString("Select / drag"));
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, view->screen({.02, .01}).toPoint());
        QVERIFY(wait([&] { return !c->outstanding(); }));
        auto *width = w.findChild<QLineEdit *>("selectedWidth");
        auto *height = w.findChild<QLineEdit *>("selectedHeight");
        QVERIFY(width->isVisible() && height->isVisible());
        width->setText("60");
        height->setText("30");
        auto *applyProperties = w.findChild<QPushButton *>("applySelectionProperties");
        for (auto *scroll : w.findChildren<QScrollArea *>())
            if (scroll->isAncestorOf(applyProperties))
                scroll->ensureWidgetVisible(applyProperties);
        QTest::qWait(10);
        QTest::mouseClick(applyProperties, Qt::LeftButton);
        bool previewed =
            wait([&] { return !c->outstanding() && c->state().phase == Phase::PreviewReady; });
        QVERIFY2(previewed, qPrintable(c->state().message + " / " +
                                       w.findChild<QLabel *>("sketchContext")->text() +
                                       " / phase " + QString::number(int(c->state().phase))));
        QCOMPARE(c->state().revision, revision);
        QVERIFY(part(*c).value("sketches").toArray().empty());
        w.resize(1280, 800);
        QTest::qWait(30);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, view->screen({.006, 0}).toPoint());
        auto *dimension = button(w, "sketch.dimension");
        QVERIFY(dimension);
        // The command is offered once the worker is idle again, which is not instantaneous.
        bool dimensionOffered = wait([&] { return dimension->isEnabled(); });
        QVERIFY2(dimensionOffered,
                 qPrintable(
                     QString("ready %1 / outstanding %2 / phase %3 / editing %4 / "
                             "dimension available %5 / %6 / %7")
                         .arg(c->ready())
                         .arg(c->outstanding())
                         .arg(int(c->state().phase))
                         .arg(panel->active())
                         .arg(panel->dimensionAvailable())
                         .arg(c->state().message, w.findChild<QLabel *>("sketchContext")->text())));
        QSignalSpy dimensionPreviews(c, &Client::sketchPreview);
        auto modalAction = test::whenModal(&w, [](QDialog *dialog) {
            if (dialog) {
                dialog->findChild<QLineEdit *>("dimensionExpression")->setText("8 mm");
                dialog->findChild<QPushButton *>("dimensionPreview")->click();
                auto *apply = dialog->findChild<QPushButton *>("dimensionApply");
                if (wait([&] { return apply->isEnabled(); }))
                    apply->click();
                else
                    dialog->reject();
            }
        });
        QTest::mouseClick(dimension, Qt::LeftButton);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, QPoint(view->width() - 30, 70));
        QVERIFY2(wait([&] { return !c->outstanding() && c->state().phase == Phase::PreviewReady; }),
                 qPrintable(c->state().message));
        QCOMPARE(c->state().revision, revision);
        QVERIFY(!dimensionPreviews.empty());
        auto beforeDrag = sketch::parse(dimensionPreviews.last()[0].value<QCborArray>())[0];
        QVERIFY(std::abs(beforeDrag.entities[0].point.x - firstWorld.x) < 1e-12 &&
                std::abs(beforeDrag.entities[0].point.y - firstWorld.y) < 1e-12);
        // The worker can move a radius-driven circle's centre while preserving
        // its radius. Await the solved preview rather than assuming a local rejection.
        QSignalSpy dragPreviews(c, &Client::sketchPreview);
        panel->setTool("Select / drag");
        auto radiusPixel = view->screen({firstWorld.x + .008, firstWorld.y}).toPoint();
        QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, radiusPixel);
        QMouseEvent resize(QEvent::MouseMove, radiusPixel + QPoint(20, 0),
                           view->mapToGlobal(radiusPixel + QPoint(20, 0)), Qt::NoButton,
                           Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view, &resize);
        QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, radiusPixel + QPoint(20, 0));
        QVERIFY(wait([&] { return !c->outstanding() && !dragPreviews.empty(); }));
        auto dragged = sketch::parse(dragPreviews.last()[0].value<QCborArray>())[0];
        QVERIFY(std::abs(dragged.entities[1].radius - .008) < 1e-10);
        QCOMPARE(dragged.constraints.back().id, beforeDrag.constraints.back().id);
        QCOMPARE(dragged.constraints.back().expression, beforeDrag.constraints.back().expression);
        auto *context = w.findChild<QLabel *>("sketchContext");
        QVERIFY2(context->text().contains("Constrained drag preview"), qPrintable(context->text()));
        QCOMPARE(c->state().phase, Phase::PreviewReady);
        QTest::qWait(30);
        QVERIFY(context->visibleRegion().boundingRect().height() >=
                context->heightForWidth(context->width()));
        QVERIFY(!w.findChild<QWidget *>("numericSketchInput")->isVisible());
        QVERIFY(!w.findChild<QWidget *>("advancedSketchInput")->isVisible());
        if (native) {
            auto folder = qEnvironmentVariable("CAD_ARTIFACT_DIR");
            QVERIFY(!folder.isEmpty());
            QVERIFY(w.grab().save(folder + "/workspace-editing.png"));
        }
        auto *finish = w.findChild<QPushButton *>("acceptSketchButton");
        QVERIFY(finish->visibleRegion().boundingRect().height() > 0);
        QTest::mouseClick(finish, Qt::LeftButton);
        QVERIFY(wait([&] { return !c->outstanding() && c->state().revision == revision + 1; }));
        QVERIFY(!panel->active());
        auto sketches = sketch::parse(part(*c).value("sketches").toArray());
        QCOMPARE(sketches.size(), size_t(1));
        QCOMPARE(sketches[0].entities.size(), size_t(10));
        QVERIFY(std::abs(sketches[0].entities[0].point.x - dragged.entities[0].point.x) < 1e-12 &&
                std::abs(sketches[0].entities[0].point.y - dragged.entities[0].point.y) < 1e-12);
        auto circleId = sketches[0].entities[1].id;
        QVERIFY(std::abs(sketches[0].entity(circleId).radius - .008) < 1e-10);
        auto *rootItem = tree->topLevelItem(0);
        rootItem->setExpanded(false);
        c->projectCommand("RenameDocument", sketch::fields({{"name", "Bracket"}}));
        QVERIFY(wait([&] { return !c->outstanding() && c->state().revision == revision + 2; }));
        QVERIFY(!tree->topLevelItem(0)->isExpanded());
        tree->topLevelItem(0)->setExpanded(true);
        c->createDocument("Assembly", "Assembly");
        QVERIFY(wait([&] { return !c->outstanding() && c->state().documentRecords.size() == 2; }));
        QVERIFY(!w.command("sketch.tool.Circle")->isEnabled());
        QVERIFY(!w.command("sketch")->isEnabled());
        QVERIFY(tabs->isTabEnabled(3));
        QVERIFY(w.command("assembly")->isEnabled());
        c->switchDocument(partId);
        QVERIFY(wait([&] { return !c->outstanding() && c->state().activeDocument == partId; }));
        if (native) {
            auto folder = qEnvironmentVariable("CAD_ARTIFACT_DIR");
            QVERIFY(w.grab().save(folder + "/workspace-model.png"));
        }
        auto saved = files.filePath("workspace.cadproj");
        c->saveProject(saved);
        QVERIFY(wait(
            [&] { return !c->outstanding() && c->state().revision == c->state().savedRevision; }));
        w.saveLayout();
        if (native) {
            auto folder = qEnvironmentVariable("CAD_ARTIFACT_DIR");
            QFile f(folder + "/workspace.json");
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(
                        QJsonObject{{"platform", QGuiApplication::platformName()},
                                    {"DPR", w.devicePixelRatioF()},
                                    {"left_property_manager", true},
                                    {"command_tabs", 3},
                                    {"resize_while_drawing", true},
                                    {"dimensions_via_shared_action", true},
                                    {"physical_trackpad", "Blocked: application events only"}})
                        .toJson());
        }
        w.close();
        QTemporaryDir other(QDir::tempPath() + "/cad-module3-layout-XXXXXX");
        QVERIFY(other.isValid());
        mark(other.path());
        MainWindow restored(prefs, nullptr, other.path());
        restored.show();
        QVERIFY(wait([&] { return restored.workerClient()->ready(); }));
        QCOMPARE(restored.dockWidgetArea(restored.findChild<QDockWidget *>("modelDock")),
                 Qt::LeftDockWidgetArea);
        restored.close();
    }
};
int main(int argc, char **argv) {
    QSurfaceFormat f;
    f.setVersion(3, 3);
    f.setProfile(QSurfaceFormat::CoreProfile);
    f.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(f);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    Workspace test;
    return QTest::qExec(&test, argc, argv);
}
#include "workspace.moc"
