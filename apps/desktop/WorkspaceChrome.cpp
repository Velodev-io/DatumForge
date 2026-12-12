#include "FeaturePanel.hpp"
#include "MainWindow.hpp"
#include "SketchPanel.hpp"
#include "Theme.hpp"
#include "protocol/Client.hpp"
#include "render/Viewport.hpp"
#include <QActionGroup>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QMenuBar>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
namespace cad {
void MainWindow::buildCommandTabs() {
    auto *manager = findChild<QTabWidget *>("managerTabs");
    auto *reference = findChild<QWidget *>("referenceProperties");
    manager->removeTab(1);
    propertyPages = new QStackedWidget;
    propertyPages->setObjectName("propertyPages");
    propertyPages->addWidget(reference);
    propertyPages->addWidget(sketchPanel->propertyManager());
    auto *empty = new QLabel("Select a Part sketch to edit geometry");
    empty->setAlignment(Qt::AlignTop);
    empty->setMargin(12);
    empty->setWordWrap(true);
    propertyPages->addWidget(empty);
    manager->insertTab(1, propertyPages, "Properties");
    resizeDocks({findChild<QDockWidget *>("modelDock")}, {320}, Qt::Horizontal);
    auto *tools = menuBar()->addMenu("&Sketch");
    auto add = [&](QString id, QString title, QString reason = QString()) {
        auto *a = commands.add(this, id, title, {}, reason);
        tools->addAction(a);
        addAction(a);
        return a;
    };
    auto *edit = add("sketch.edit", "Edit Sketch");
    connect(edit, &QAction::triggered, this, [this] { sketchPanel->editSelected(); });
    auto *finish = add("sketch.finish", "Finish Sketch");
    connect(finish, &QAction::triggered, this, [this] { sketchPanel->finish(); });
    auto *cancel = add("sketch.cancel", "Cancel Sketch");
    connect(cancel, &QAction::triggered, sketchPanel, &SketchPanel::discard);
    auto *dimension = add("sketch.dimension", "Smart Dimension");
    connect(dimension, &QAction::triggered, sketchPanel, &SketchPanel::dimensionSelection);
    for (auto axis : {"Horizontal", "Vertical"}) {
        auto *action = add("sketch.dimension." + QString(axis), QString(axis) + " Dimension");
        connect(action, &QAction::triggered, sketchPanel,
                [this, axis] { sketchPanel->startSmartDimension(QString(axis) + "Distance"); });
    }
    auto *ordinates = add("sketch.ordinates", "Ordinates");
    connect(ordinates, &QAction::triggered, sketchPanel, &SketchPanel::ordinateSelection);
    auto *path = add("sketch.pathLength", "Path length");
    connect(path, &QAction::triggered, sketchPanel, &SketchPanel::pathSelection);
    auto *inference = add("sketch.infer", "Review relations");
    connect(inference, &QAction::triggered, sketchPanel, &SketchPanel::inferSelection);
    auto *fullyDefine = add("sketch.fullyDefine", "Fully Define");
    connect(fullyDefine, &QAction::triggered, sketchPanel, &SketchPanel::fullyDefineSelection);
    auto *relations = add("sketch.displayRelations", "Display/Delete Relations");
    connect(relations, &QAction::triggered, sketchPanel, &SketchPanel::displayRelations);
    auto *remove = add("sketch.delete", "Delete");
    connect(remove, &QAction::triggered, sketchPanel, &SketchPanel::removeSelection);
    // CM2 sketch editing operations: each opens its PropertyManager in the active sketch.
    // The Sketch tab shows the short label; menus and tooltips the full command name.
    for (auto [id, title, label, family, mode] : std::initializer_list<
             std::tuple<const char *, const char *, const char *, const char *, const char *>>{
             {"sketch.op.Fillet", "Sketch Fillet", "Fillet", "Fillet", "Fillet"},
             {"sketch.op.Chamfer", "Sketch Chamfer", "Chamfer", "Fillet", "Chamfer"},
             {"sketch.op.Offset", "Offset Entities", "Offset", "Offset", "Offset entities"},
             {"sketch.op.Mirror", "Mirror Entities", "Mirror", "Mirror", "Mirror"},
             {"sketch.op.DynamicMirror", "Dynamic Mirror", "Dyn. Mirror", "Mirror",
              "Dynamic mirror"},
             {"sketch.op.LinearPattern", "Linear Sketch Pattern", "Pattern", "Pattern",
              "Linear pattern"},
             {"sketch.op.CircularPattern", "Circular Sketch Pattern", "Circ. Pattern", "Pattern",
              "Circular pattern"},
             {"sketch.op.Move", "Move Entities", "Move", "Move", "Move"},
             {"sketch.op.Copy", "Copy Entities", "Copy", "Move", "Copy"},
             {"sketch.op.Rotate", "Rotate Entities", "Rotate", "Move", "Rotate"},
             {"sketch.op.Scale", "Scale Entities", "Scale", "Move", "Scale"}}) {
        auto *action = add(id, title);
        action->setIconText(label);
        connect(action, &QAction::triggered, sketchPanel,
                [this, family = QString(family), mode = QString(mode)] {
                    sketchPanel->beginEditOperation(family, mode);
                });
    }
    // CM2-B: reopen an applied sketch pattern from one of its seeds or instances.
    auto *editPattern = add("sketch.op.EditPattern", "Edit Sketch Pattern");
    editPattern->setIconText("Edit Pattern");
    connect(editPattern, &QAction::triggered, sketchPanel, &SketchPanel::beginEditPattern);
    auto *group = new QActionGroup(this);
    group->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    for (auto name : {"Select / drag", "Line", "Rectangle", "Circle", "Perimeter Circle", "Arc",
                      "3 Point Arc", "Tangent Arc", "Slot", "Ellipse", "EllipticalArc", "Parabola",
                      "Spline", "Polyline", "Point", "Trim / extend"}) {
        auto *action =
            add("sketch.tool." + QString(name), QString(name) == "Select / drag" ? "Select"
                                                : QString(name) == "Arc"         ? "Centerpoint Arc"
                                                                                 : name);
        action->setCheckable(true);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, name](bool checked) {
            sketchPanel->setTool(checked ? name : "Select / drag");
            refreshCommandTabs();
        });
    }
    auto *grid = add("sketch.grid", "Grid snap");
    grid->setCheckable(true);
    auto *check = findChild<QCheckBox *>("sketchGrid");
    connect(grid, &QAction::toggled, check, &QCheckBox::setChecked);
    connect(check, &QCheckBox::toggled, grid, &QAction::setChecked);
    for (auto pair :
         {std::pair{"revolve", "Revolved Boss/Base"}, std::pair{"extrude.cut", "Extruded Cut"},
          std::pair{"revolve.cut", "Revolved Cut"}, std::pair{"draft", "Draft"},
          std::pair{"fillet", "Fillet"}, std::pair{"chamfer", "Chamfer"},
          std::pair{"hole", "Hole Wizard"}, std::pair{"rib", "Rib"},
          std::pair{"pattern", "Linear Pattern"}, std::pair{"circularPattern", "Circular Pattern"},
          std::pair{"mirror", "Mirror"}, std::pair{"thread", "Cosmetic Thread"},
          std::pair{"shell", "Shell"}, std::pair{"sweep", "Swept Boss/Base"},
          std::pair{"loft", "Lofted Boss/Base"}})
        add(pair.first, pair.second, "Exact modeling intent");
    auto *sketch3d = add("sketch.3d", "3D Sketch");
    connect(sketch3d, &QAction::triggered, this, [this] {
        sketchPanel->begin3D();
        refresh();
    });
    for (auto pair : {std::pair{"curve.projected", "Projected Curve"},
                      std::pair{"curve.composite", "Composite Curve"},
                      std::pair{"curve.helix", "Helix / Spiral"}}) {
        auto *action = add(pair.first, pair.second, "Derived reference curve");
        QString kind = QString(pair.first) == "curve.projected"   ? "ProjectedCurve"
                       : QString(pair.first) == "curve.composite" ? "CompositeCurve"
                                                                  : "HelixSpiral";
        connect(action, &QAction::triggered, this, [this, kind] { featurePanel->begin(kind); });
    }
    for (auto pair : {std::pair{"massProperties", "Mass Properties"},
                      std::pair{"sectionProperties", "Section Properties"},
                      std::pair{"material.manage", "Material..."},
                      std::pair{"appearance.manage", "Appearance..."},
                      std::pair{"sectionView", "Section View"}}) {
        add(pair.first, pair.second, "Physical evaluation and sectioning");
    }
    auto *toolbar = addToolBar("CommandManager");
    toolbar->setObjectName("commandManager");
    toolbar->setMovable(false);
    toolbar->setFloatable(false);
    insertToolBarBreak(toolbar);
    commandTabs = new QTabWidget;
    commandTabs->setObjectName("commandTabs");
    commandTabs->setDocumentMode(true);
    // SolidWorks places the CommandManager tabs beneath the command buttons.
    commandTabs->setTabPosition(QTabWidget::South);
    commandTabs->setElideMode(Qt::ElideNone);
    commandTabs->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto page = [&](QString name, QStringList ids) {
        auto *bar = new QToolBar;
        bar->setObjectName("commands" + name);
        bar->setMovable(false);
        bar->setIconSize({22, 22});
        bar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        for (auto &id : ids) {
            if (id.isEmpty())
                bar->addSeparator();
            else
                bar->addAction(commands.get(id));
        }
        commandTabs->addTab(bar, name);
    };
    page("Features", {"sketch",          "sketch.3d",       "sketch.edit", "",       "extrude",
                      "revolve",         "sweep",           "loft",        "",       "extrude.cut",
                      "revolve.cut",     "draft",           "shell",       "rib",    "",
                      "fillet",          "chamfer",         "hole",        "thread", "",
                      "curve.projected", "curve.composite", "curve.helix", "",       "pattern",
                      "circularPattern", "mirror"});
    page("Sketch",
         {"sketch", "sketch.3d", "sketch.edit", "", "sketch.tool.Select / drag", "sketch.tool.Line",
          "sketch.tool.Rectangle", "sketch.tool.Slot", "sketch.tool.Ellipse", "sketch.tool.Spline",
          "sketch.tool.Trim / extend", "sketch.tool.Circle", "sketch.tool.Arc",
          "sketch.tool.Polyline", "sketch.tool.Point", "",
          // Ordinate and Path Length are in the Smart Dimension flyout.
          "sketch.dimension", "", "sketch.op.Fillet", "sketch.op.Offset", "sketch.op.Mirror",
          "sketch.op.LinearPattern", "sketch.op.Move", "", "sketch.infer", "sketch.fullyDefine",
          "sketch.displayRelations", "sketch.delete", "sketch.grid", "", "sketch.finish"});
    auto *sketchBar = commandTabs->findChild<QToolBar *>("commandsSketch");
    auto *dimensionButton =
        qobject_cast<QToolButton *>(sketchBar->widgetForAction(commands.get("sketch.dimension")));
    auto *dimensionMenu = new QMenu(dimensionButton);
    for (auto id : {"sketch.dimension", "sketch.dimension.Horizontal", "sketch.dimension.Vertical",
                    "sketch.ordinates", "sketch.pathLength"})
        dimensionMenu->addAction(commands.get(id));
    dimensionButton->setObjectName("sketchDimensionFlyout");
    dimensionButton->setMenu(dimensionMenu);
    dimensionButton->setPopupMode(QToolButton::MenuButtonPopup);
    auto *arcButton =
        qobject_cast<QToolButton *>(sketchBar->widgetForAction(commands.get("sketch.tool.Arc")));
    auto *ellipseButton = qobject_cast<QToolButton *>(
        sketchBar->widgetForAction(commands.get("sketch.tool.Ellipse")));
    auto *ellipseMenu = new QMenu(ellipseButton);
    for (auto name : {"Ellipse", "EllipticalArc", "Parabola"}) {
        auto action = commands.get("sketch.tool." + QString(name));
        ellipseMenu->addAction(action);
        connect(action, &QAction::triggered, ellipseButton,
                [ellipseButton, action] { ellipseButton->setDefaultAction(action); });
    }
    ellipseButton->setMenu(ellipseMenu);
    ellipseButton->setPopupMode(QToolButton::MenuButtonPopup);
    ellipseButton->setObjectName("sketchConicFlyout");
    auto *arcMenu = new QMenu(arcButton);
    for (auto name : {"Arc", "3 Point Arc", "Tangent Arc"}) {
        auto *action = commands.get("sketch.tool." + QString(name));
        arcMenu->addAction(action);
        connect(action, &QAction::triggered, arcButton,
                [arcButton, action] { arcButton->setDefaultAction(action); });
    }
    connect(sketchPanel, &SketchPanel::toolChanged, arcButton, [this, arcButton](QString name) {
        if (name == "Arc" || name == "3 Point Arc" || name == "Tangent Arc")
            arcButton->setDefaultAction(commands.get("sketch.tool." + name));
    });
    // Circle and Perimeter Circle share one flyout, as in SOLIDWORKS, so the Sketch tab keeps
    // its width.
    auto *circleButton =
        qobject_cast<QToolButton *>(sketchBar->widgetForAction(commands.get("sketch.tool.Circle")));
    auto *circleMenu = new QMenu(circleButton);
    for (auto name : {"Circle", "Perimeter Circle"}) {
        auto *action = commands.get("sketch.tool." + QString(name));
        circleMenu->addAction(action);
        connect(action, &QAction::triggered, circleButton,
                [circleButton, action] { circleButton->setDefaultAction(action); });
    }
    connect(sketchPanel, &SketchPanel::toolChanged, circleButton,
            [this, circleButton](QString name) {
                if (name == "Circle" || name == "Perimeter Circle")
                    circleButton->setDefaultAction(commands.get("sketch.tool." + name));
            });
    circleButton->setObjectName("sketchCircleFlyout");
    circleButton->setMenu(circleMenu);
    circleButton->setPopupMode(QToolButton::MenuButtonPopup);
    // The editing tools share flyouts as in SOLIDWORKS: Fillet/Chamfer, Mirror/Dynamic Mirror,
    // Linear/Circular pattern and Move/Copy/Rotate/Scale.
    for (auto [first, name, members] :
         std::initializer_list<std::tuple<const char *, const char *, QStringList>>{
             {"sketch.op.Fillet", "sketchFilletFlyout", {"sketch.op.Fillet", "sketch.op.Chamfer"}},
             {"sketch.op.Mirror",
              "sketchMirrorFlyout",
              {"sketch.op.Mirror", "sketch.op.DynamicMirror"}},
             {"sketch.op.LinearPattern",
              "sketchPatternFlyout",
              {"sketch.op.LinearPattern", "sketch.op.CircularPattern", "sketch.op.EditPattern"}},
             {"sketch.op.Move",
              "sketchMoveFlyout",
              {"sketch.op.Move", "sketch.op.Copy", "sketch.op.Rotate", "sketch.op.Scale"}}}) {
        auto *button = qobject_cast<QToolButton *>(sketchBar->widgetForAction(commands.get(first)));
        if (!button)
            continue;
        auto *menu = new QMenu(button);
        for (auto id : members) {
            auto *action = commands.get(id);
            menu->addAction(action);
            connect(action, &QAction::triggered, button,
                    [button, action] { button->setDefaultAction(action); });
        }
        button->setObjectName(name);
        button->setMenu(menu);
        button->setPopupMode(QToolButton::MenuButtonPopup);
    }
    arcButton->setObjectName("sketchArcFlyout");
    arcButton->setMenu(arcMenu);
    arcButton->setPopupMode(QToolButton::MenuButtonPopup);
    page("Evaluate",
         {"measure", "massProperties", "sectionProperties", "material.manage", "appearance.manage",
          "sectionView", "fit", "", "view.Isometric", "view.Front", "view.Top", "view.Right"});
    toolbar->addWidget(commandTabs);
    auto *quick = findChild<QToolBar *>("workspaceToolbar");
    quick->insertAction(commands.get("fit"), commands.get("undo"));
    quick->insertAction(commands.get("fit"), commands.get("redo"));
    quick->removeAction(commands.get("measure"));
    auto *rail = new QToolBar("Task Pane", this);
    rail->setObjectName("taskPaneRail");
    rail->setMovable(false);
    rail->setIconSize({20, 20});
    addToolBar(Qt::RightToolBarArea, rail);
    auto *resources = findChild<QDockWidget *>("resourcesDock");
    resources->toggleViewAction()->setIcon(commands.get("view.Top")->icon());
    resources->toggleViewAction()->setToolTip("Show or hide navigation help");
    rail->addAction(resources->toggleViewAction());
    commands.get("fit")->setShortcutContext(Qt::WidgetShortcut);
    sceneView()->addAction(commands.get("fit"));
    sketchPanel->canvas()->addAction(commands.get("fit"));
    commands.get("measure")->setShortcutContext(Qt::WidgetShortcut);
    sceneView()->addAction(commands.get("measure"));
    editContext = new QLabel;
    editContext->setObjectName("editContext");
    editContext->setContentsMargins(12, 0, 8, 0);
    statusBar()->addPermanentWidget(editContext);
    connect(tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) {
        if (item->data(0, Qt::UserRole + 1).toString() != state().activeDocument ||
            client->outstanding())
            return;
        auto sketch = item->data(0, Qt::UserRole + 3).toString();
        auto plane = item->data(0, Qt::UserRole + 4).toString();
        if (!sketch.isEmpty()) {
            sketchPanel->chooseSketch(sketch);
            sketchPanel->editSelected();
        } else if (!plane.isEmpty() && !sketchPanel->active()) {
            sketchPanel->choosePlane(plane);
            sketchPanel->begin();
        }
    });
    setStyleSheet(solidWorksStyleSheet());
}
void MainWindow::refreshCommandTabs() {
    if (!commandTabs || !sketchPanel)
        return;
    bool part = false;
    QString unit;
    for (auto value : state().documentRecords) {
        auto d = value.toMap();
        if (d.value("id").toString() == state().activeDocument) {
            part = d.value("type").toString() == "Part";
            unit = d.value("units").toString();
        }
    }
    bool editing = part && sketchPanel->active(), idle = client->ready() && !client->outstanding();
    auto available = [&](QString id, bool enabled, QString why) {
        auto *a = commands.get(id);
        a->setEnabled(enabled);
        a->setProperty("unavailableReason", enabled ? QString() : why);
        a->setToolTip(enabled ? a->text() : a->text() + " — " + why);
    };
    for (auto name : {"Select / drag", "Line", "Rectangle", "Circle", "Perimeter Circle", "Arc",
                      "3 Point Arc", "Tangent Arc", "Slot", "Ellipse", "EllipticalArc", "Parabola",
                      "Spline", "Polyline", "Point", "Trim / extend"}) {
        auto *a = commands.get("sketch.tool." + QString(name));
        available(a->objectName(), editing && idle, "Start or edit a sketch");
        if (editing && idle && QString(name) == "3 Point Arc")
            a->setToolTip("3 Point Arc — click start/end, move to bend, click to finish");
        if (editing && idle && QString(name) == "Perimeter Circle")
            a->setToolTip("Perimeter Circle — click three points on the circle; click lines to "
                          "make it tangent to them");
        if (editing && idle && QString(name) == "Tangent Arc")
            a->setToolTip("Tangent Arc — choose a line/arc endpoint, move or drag to size");
        if (QString(name) == "Arc" && editing && idle)
            a->setToolTip("Centerpoint Arc — click center, move/click start, move/click end");
        if ((QString(name) == "Line" || QString(name) == "Polyline") && editing && idle)
            a->setToolTip(QString(name) +
                          " — click vertices; double-click ends the chain; press A or return to "
                          "the last endpoint for Tangent Arc; click tool again to select");
        a->setChecked(editing && sketchPanel->toolName() == name);
    }
    available("sketch.edit",
              part && idle && !editing && !sketchPanel->sketchId().isEmpty() &&
                  sketchPanel->selectionEditable(),
              "Select an editable Part sketch; converted members are edited through their sources");
    available("sketch.finish", editing && idle, "No sketch edit is active");
    available("sketch.cancel",
              editing && findChild<QPushButton *>("cancelSketchButton")->isEnabled(),
              "No cancelable sketch edit is active");
    available("sketch.dimension", editing && idle && sketchPanel->dimensionAvailable(),
              "Edit a sketch with the worker ready");
    for (auto axis : {"Horizontal", "Vertical"})
        available("sketch.dimension." + QString(axis),
                  editing && idle && sketchPanel->dimensionAvailable(),
                  "Edit a sketch with the worker ready");
    available("sketch.ordinates", editing && idle && sketchPanel->ordinateAvailable(),
              "Select one or more points in an active sketch");
    available("sketch.pathLength", editing && idle && sketchPanel->pathAvailable(),
              "Select curves forming one connected path");
    available("sketch.infer", editing && idle && sketchPanel->proposalAvailable(),
              "Create geometry in an active sketch");
    available("sketch.fullyDefine", editing && idle && sketchPanel->proposalAvailable(),
              "Create geometry in an active sketch");
    available("sketch.displayRelations", editing && idle, "Edit a sketch");
    for (auto id :
         {"sketch.op.Fillet", "sketch.op.Chamfer", "sketch.op.Offset", "sketch.op.Mirror",
          "sketch.op.DynamicMirror", "sketch.op.LinearPattern", "sketch.op.CircularPattern",
          "sketch.op.Move", "sketch.op.Copy", "sketch.op.Rotate", "sketch.op.Scale"})
        available(id, editing && idle && !sketchPanel->is3DSketch(), "Edit a 2D sketch");
    available("sketch.op.EditPattern", editing && idle && sketchPanel->patternEditAvailable(),
              "Select one seed or instance of a sketch pattern");
    available("sketch.delete", editing && idle && !sketchPanel->selectedEntity().isEmpty(),
              "Select geometry in an active sketch");
    available("sketch.grid", part, "Open a Part document");
    // SP-S: while sketching the standard views orient the sketch view (no model needed).
    for (auto name : {"Isometric", "Front", "Top", "Right"})
        available("view." + QString(name), idle && (editing || bool(client->mesh())),
                  "Load a 3D reference scene");
    if (editing && !wasSketchEditing) {
        commandTabs->setCurrentIndex(1);
        findChild<QTabWidget *>("managerTabs")->setCurrentIndex(1);
    } else if (!editing && wasSketchEditing)
        findChild<QTabWidget *>("managerTabs")->setCurrentIndex(0);
    wasSketchEditing = editing;
    editContext->setText(unit + (editing ? " · Editing " + sketchPanel->sketchName()
                                 : part  ? " · Part"
                                         : ""));
    propertyPages->setCurrentIndex(state().projectOpen ? (part ? 1 : 2) : 0);
    refreshFeatures();
    refreshAssemblyUI();
    refreshDrawingUI();
    refreshDatumUI();
    refreshEvaluationUI();
}
} // namespace cad
