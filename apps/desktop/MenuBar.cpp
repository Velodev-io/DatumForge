// SolidWorks-parity SP-E: one File/Edit/View/Insert/Tools/Window/Help menu bar.
// Workspace modules register their commands while they are built; this regroups every
// registered action into the SolidWorks menu structure without changing what they do.
#include "MainWindow.hpp"
#include "render/Viewport.hpp"
#include <QMenuBar>
#include <QMessageBox>
#include <QToolBar>
namespace cad {
void MainWindow::arrangeSolidWorksMenus() {
    QMap<QString, QList<QAction *>> previous;
    for (auto *entry : menuBar()->actions())
        if (auto *menu = entry->menu())
            previous[menu->title().remove('&')] = menu->actions();
    menuBar()->clear();
    QSet<QAction *> placed;
    auto put = [&](QMenu *menu, std::initializer_list<const char *> ids) {
        for (auto id : ids)
            if (auto *action = commands.get(id)) {
                menu->addAction(action);
                placed.insert(action);
            }
    };
    // Anything a module added that has no SolidWorks home keeps its original menu group.
    auto carry = [&](QMenu *menu, QString title) {
        for (auto *action : previous.value(title))
            if (!action->isSeparator() && !placed.contains(action)) {
                menu->addAction(action);
                placed.insert(action);
            }
    };
    // Test probes never join user menus; development builds list them under Tools > Developer.
    for (auto id : {"reference", "instances", "restart", "outcome"})
        placed.insert(commands.get(id));

    auto *file = menuBar()->addMenu("&File");
    put(file, {"new", "open", "close", "project.close"});
    file->addSeparator();
    put(file, {"save", "saveAs", "document.new"});
    file->addSeparator();
    put(file, {"exchange", "recover"});
    carry(file, "File");

    auto *edit = menuBar()->addMenu("&Edit");
    carry(edit, "Edit");

    auto *view = menuBar()->addMenu("&View");
    auto *display = view->addMenu("&Display");
    for (int i = 0; i < viewMode->count(); ++i) {
        auto text = viewMode->itemText(i);
        auto *style = display->addAction(text);
        style->setCheckable(true);
        style->setChecked(viewMode->currentText() == text);
        connect(style, &QAction::triggered, viewMode, [this, style, text] {
            viewMode->setCurrentText(text);
            style->setChecked(true); // Re-selecting the current style keeps it checked.
        });
        connect(viewMode, &QComboBox::currentTextChanged, style,
                [style, text](const QString &current) { style->setChecked(current == text); });
    }
    auto *orientation = view->addMenu("&Orientation");
    put(orientation, {"view.Front", "view.Top", "view.Right", "view.Isometric"});
    put(view, {"fit", "sectionView"});
    view->addSeparator();
    carry(view, "View");

    auto *insert = menuBar()->addMenu("&Insert");
    put(insert->addMenu("&Boss/Base"), {"extrude", "revolve", "sweep", "loft"});
    put(insert->addMenu("&Cut"), {"extrude.cut", "revolve.cut"});
    put(insert->addMenu("&Features"), {"fillet", "chamfer", "hole", "draft", "shell", "rib"});
    put(insert->addMenu("&Pattern/Mirror"), {"pattern", "circularPattern", "mirror"});
    auto *reference = insert->addMenu("&Reference Geometry");
    put(reference, {"supports.edit"});
    carry(reference, "Reference geometry");
    put(insert->addMenu("C&urve"), {"curve.projected", "curve.composite", "curve.helix"});
    put(insert->addMenu("&Annotations"), {"thread"});
    insert->addSeparator();
    put(insert, {"sketch", "sketch.3d"});
    insert->addSeparator();
    put(insert, {"assembly"});
    auto *drawing = insert->addMenu("&Drawing");
    carry(drawing, "Drawing");

    auto *tools = menuBar()->addMenu("&Tools");
    auto *entities = tools->addMenu("Sketch &Entities");
    for (auto name : {"Select / drag", "Line", "Rectangle", "Circle", "Perimeter Circle", "Arc",
                      "3 Point Arc", "Tangent Arc", "Slot", "Ellipse", "EllipticalArc", "Parabola",
                      "Spline", "Polyline", "Point"})
        if (auto *action = commands.get("sketch.tool." + QString(name))) {
            entities->addAction(action);
            placed.insert(action);
        }
    auto *sketchTools = tools->addMenu("Sketch &Tools");
    put(sketchTools, {"sketch.tool.Trim / extend",
                      "sketch.op.Fillet",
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
                      "sketch.op.Scale",
                      "sketch.edit",
                      "sketch.finish",
                      "sketch.cancel",
                      "sketch.infer",
                      "sketch.fullyDefine",
                      "sketch.displayRelations",
                      "sketch.delete",
                      "sketch.grid"});
    put(tools->addMenu("&Dimensions"),
        {"sketch.dimension", "sketch.dimension.Horizontal", "sketch.dimension.Vertical",
         "sketch.ordinates", "sketch.pathLength"});
    put(tools->addMenu("E&valuate"), {"measure", "massProperties", "sectionProperties"});
    put(tools, {"material.manage", "appearance.manage", "history"});
    for (auto title : {"Tools", "Inspect", "Sketch"})
        carry(tools, title);
#ifndef CAD_RELEASE_PACKAGE
    auto *developer = tools->addMenu("Developer");
    for (auto id : {"reference", "instances", "restart", "outcome"})
        if (auto *action = commands.get(id))
            developer->addAction(action);
#endif

    // Heads-up View: zoom, orientation and section ahead of the selection/display controls.
    if (auto *headsUp = viewport->findChild<QToolBar *>("viewportToolbar")) {
        auto *first = headsUp->actions().value(0);
        for (auto id :
             {"fit", "view.Front", "view.Top", "view.Right", "view.Isometric", "sectionView"})
            if (auto *action = commands.get(id))
                headsUp->insertAction(first, action);
        headsUp->insertSeparator(first);
        viewport->placeHeadsUp();
    }

    auto *window = menuBar()->addMenu("&Window");
    carry(window, "Workspace");

    auto *help = menuBar()->addMenu("&Help");
    auto *navigation = help->addAction("Mouse and keyboard");
    connect(navigation, &QAction::triggered, this, [this] {
        QMessageBox::information(
            this, "Mouse and keyboard",
            "Middle drag: rotate\nCtrl + middle drag: pan\nShift + middle drag: zoom\n"
            "Wheel: zoom\nAlt + left drag: rotate (trackpad)\nAlt + Shift + left drag: pan\n"
            "Right click: shortcut menu\nF: zoom to fit");
    });
    // Remaining modules' menus are kept rather than dropped.
    for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
        QList<QAction *> rest;
        for (auto *action : it.value())
            if (!action->isSeparator() && !placed.contains(action))
                rest.append(action);
        if (!rest.isEmpty())
            menuBar()
                ->insertMenu(help->menuAction(), new QMenu(it.key(), this))
                ->menu()
                ->addActions(rest);
    }
}
} // namespace cad
