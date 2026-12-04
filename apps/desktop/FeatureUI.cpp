#include "AssemblyPanel.hpp"
#include "FeaturePanel.hpp"
#include "HistoryPanel.hpp"
#include "MainWindow.hpp"
#include "SketchPanel.hpp"
#include "render/Viewport.hpp"
#include <QDockWidget>
#include <QToolBar>
namespace cad {
void MainWindow::refreshFeatures() {
    if (!featurePanel)
        return;
    QCborMap active;
    for (auto value : state().documentRecords) {
        auto d = value.toMap();
        if (d.value("id").toString() == state().activeDocument)
            active = d;
    }
    bool idle = client->ready() && !client->outstanding(),
         part = active.value("type").toString() == "Part";
    bool sketchEdit = sketchPanel && sketchPanel->active(),
         edit = featurePanel->active() || (historyPanel && historyPanel->active());
    featurePanel->install(active, idle);
    bool threadsVisible = true;
    for (auto value : active.value("parameters").toArray())
        if (value.toMap().value("name") == "DisplayCosmeticThreads")
            threadsVisible = value.toMap().value("value_si").toDouble() != 0;
    viewport->setCosmeticThreadsVisible(threadsVisible);
    auto available = [&](QString id, bool yes, QString reason) {
        auto *a = commands.get(id);
        a->setEnabled(yes);
        a->setProperty("unavailableReason", yes ? QString() : reason);
        a->setToolTip(a->text() + (yes ? QString() : " — " + reason));
    };
    bool sketches = !active.value("sketches").toArray().empty(),
         solids = !active.value("features").toArray().empty() ||
                  (active.contains(QStringLiteral("modeling")) &&
                   !active.value("modeling").toMap().value("intents").toArray().empty()) ||
                  (active.contains(QStringLiteral("model_supports")) &&
                   !active.value("model_supports").toMap().value("features").toArray().empty());
    for (auto id : {"extrude", "revolve", "draft", "fillet", "chamfer", "hole", "rib", "pattern",
                    "circularPattern", "mirror", "thread", "shell", "sweep", "loft"}) {
        bool profile = QString(id) == "extrude" || QString(id) == "revolve" ||
                       QString(id) == "rib" || QString(id) == "sweep" || QString(id) == "loft";
        available(id, part && idle && !sketchEdit && !edit && (profile ? sketches : solids),
                  profile ? "Accept a Part sketch first"
                          : "Requires an accepted Part solid and no active command");
    }
    for (auto id : {"extrude.cut", "revolve.cut"})
        if (commands.get(id))
            available(id, part && idle && !sketchEdit && !edit && sketches && solids,
                      "Requires a Part solid and an accepted sketch");
    if (commands.get("sketch.3d"))
        available("sketch.3d", part && idle && !sketchEdit && !edit,
                  "Requires an idle Part and no active command");
    if (commands.get("curve.projected"))
        available("curve.projected", part && idle && !sketchEdit && !edit && sketches,
                  "Requires planar sketches and no active command");
    if (commands.get("curve.composite"))
        available("curve.composite", part && idle && !sketchEdit && !edit,
                  "Requires reference curves or sketches and no active command");
    if (commands.get("curve.helix"))
        available("curve.helix", part && idle && !sketchEdit && !edit,
                  "Requires an idle Part and no active command");
    findChild<QAction *>("cancelFeatureAction")
        ->setEnabled(edit || (assemblyPanel && assemblyPanel->active()));
    if (commands.get("history"))
        available("history",
                  active.value("modeling").toMap().value("intents").toArray().empty() && part &&
                      idle && !edit && !sketchEdit && solids,
                  "Requires an accepted Part history and no active command");
    if (!part)
        return;
    viewport->setContext(active.value("units").toString() + " · " +
                         active.value("name").toString() + " · " +
                         (edit ? "Feature draft" : QString("Revision %1").arg(state().revision)));
    bool showSolid = (solids || edit) && !sketchEdit;
    // The 3D graphics area is always present for a Part. Sketch editing overlays it Normal
    // To the sketch plane; otherwise accepted sketches are drawn in 3D.
    viewport->setVisible(true);
    sketchPanel->setVisible(sketchEdit);
    syncViewportSketches(active, !sketchEdit);
    if (sketchEdit)
        syncSketchCamera();
    findChild<QToolBar *>("viewportToolbar")->setVisible(!sketchEdit);
    if (!sketchEdit) {
        findChild<QLabel *>("welcomePanel")->hide();
        viewport->setSelection(state().selection);
        viewport->setStale(state().stale);
    }
    if (edit || sketchEdit)
        exchangeShown = false;
    if (exchangeShown && !edit && !sketchEdit)
        propertyPages->setCurrentWidget(findChild<QWidget *>("exchangeProperties"));
    else if (showSolid && !edit && commandTabs->tabText(commandTabs->currentIndex()) == "Evaluate")
        propertyPages->setCurrentWidget(findChild<QWidget *>("evaluationProperties"));
    else if (showSolid)
        propertyPages->setCurrentWidget(historyPanel && historyPanel->active()
                                            ? static_cast<QWidget *>(historyPanel)
                                            : static_cast<QWidget *>(featurePanel));
    // SolidWorks returns to the FeatureManager tree when OK or Cancel closes a command.
    if (featureCommandActive && !edit && !sketchEdit)
        findChild<QTabWidget *>("managerTabs")->setCurrentIndex(0);
    featureCommandActive = edit;
    if (edit) {
        findChild<QTabWidget *>("managerTabs")->setCurrentIndex(1);
        commandTabs->setCurrentIndex(0);
        for (auto id : {"new", "open", "save", "saveAs", "document.new", "project.close", "close",
                        "undo", "redo", "sketch", "sketch.edit", "restart"})
            commands.get(id)->setEnabled(false);
        tree->setEnabled(false);
        documents->setEnabled(false);
        findChild<QWidget *>("documentProperties")->setEnabled(false);
        editContext->setText(active.value("units").toString() + " · Feature draft");
    }
    available("measure", showSolid && idle && !edit && bool(client->mesh()) && !state().stale,
              "Requires a current exact solid");
    available("fit", idle && (showSolid ? bool(client->mesh()) : true), "Wait for geometry");
}
} // namespace cad
