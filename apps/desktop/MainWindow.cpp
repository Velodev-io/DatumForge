#include "MainWindow.hpp"
#include "AssemblyPanel.hpp"
#include "DrawingPanel.hpp"
#include "FeaturePanel.hpp"
#include "HistoryPanel.hpp"
#include "SketchPanel.hpp"
#include "Theme.hpp"
#include "protocol/Client.hpp"
#include "render/Viewport.hpp"
#include <QCloseEvent>
#include <QDockWidget>
#include <QFormLayout>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
namespace cad {
MainWindow::MainWindow(QString settingsFile, QWidget *parent, QString recoveryRoot)
    : QMainWindow(parent) {
    setObjectName("cadMainWindow");
#ifdef CAD_RELEASE_PACKAGE
    setWindowTitle("DatumForge");
#else
    setWindowTitle("CAD Workbench");
#endif
    resize(1280, 800);
    settings = settingsFile.isEmpty()
                   ? std::make_unique<QSettings>()
                   : std::make_unique<QSettings>(settingsFile, QSettings::IniFormat);
    if (settings->value("appearance/theme", "SolidWorks").toString() == "SolidWorks")
        applySolidWorksTheme();
    client = new Client(this, {}, recoveryRoot);
    buildFrame();
    buildFeatureTree();
    buildProjectUI();
    sketchPanel = new SketchPanel(client, this);
    // SP-B: sketches are edited on their plane inside the 3D graphics area. The canvas is a
    // transparent overlay; the viewport follows its camera Normal To the sketch plane.
    sketchPanel->setParent(viewport);
    sketchPanel->layout()->setContentsMargins(0, 0, 0, 0);
    sketchPanel->canvas()->setOverlay(true);
    viewport->setSketchOverlay(sketchPanel);
    connect(sketchPanel->canvas(), &SketchView::cameraChanged, this, &MainWindow::syncSketchCamera);
    // CM1-D: while a sketch is edited, a selection click that the overlay does not use reaches
    // the model under it, so model edges, vertices and faces are picked for Convert Entities
    // as in SOLIDWORKS. Ctrl/Cmd or Shift adds or removes; a plain click replaces the picks.
    connect(sketchPanel->canvas(), &SketchView::modelClicked, this,
            [this](QPointF at, Qt::KeyboardModifiers modifiers) {
                auto hit = viewport->pick(sketchPanel->canvas()->mapTo(viewport, at));
                bool model = hit.kind == "Edge" || hit.kind == "Vertex" || hit.kind == "Face";
                if (modifiers & (Qt::ControlModifier | Qt::MetaModifier | Qt::ShiftModifier)) {
                    if (model)
                        emit viewport->selectionToggled(hit);
                    return;
                }
                viewport->setPicks(model ? QList<Selection>{hit} : QList<Selection>{});
            });
    connect(sketchPanel, &SketchPanel::convertEntitiesRequested, this, [this] {
        // Applied picks are used up, as a finished command clears the selection.
        if (sketchPanel->convertEntities(viewport->picked()))
            viewport->setPicks({});
    });
    connect(commands.get("sketch"), &QAction::triggered, this, [this] {
        sketchPanel->begin();
        refresh();
    });
    buildCommandTabs();
    featurePanel = new FeaturePanel(client);
    propertyPages->addWidget(featurePanel);
    // SP-D: evaluation tools leave the feature PropertyManager for an Evaluate page,
    // shown while the Evaluate CommandManager tab is active.
    auto *evaluate = new QWidget;
    evaluate->setObjectName("evaluationProperties");
    auto *evaluateLayout = new QVBoxLayout(evaluate);
    auto *evaluateTitle = new QLabel("Evaluate");
    evaluateTitle->setStyleSheet("font-weight: 600; font-size: 14px;");
    evaluateLayout->addWidget(evaluateTitle);
    evaluateLayout->addWidget(featurePanel->evaluationTools());
    evaluateLayout->addStretch(1);
    propertyPages->addWidget(evaluate);
    connect(commandTabs, &QTabWidget::currentChanged, this, [this] { refresh(); });
    historyPanel = new HistoryPanel(client);
    propertyPages->addWidget(historyPanel);
    buildExchangeUI();
    buildAssemblyUI();
    buildDrawingUI();
    buildDatumUI();
    buildEvaluationUI();
    auto *historyAction = commands.add(this, "history", "History / repair");
    addAction(historyAction);
    findChild<QToolBar *>("commandsFeatures")->addAction(historyAction);
    menuBar()->actions().last()->menu()->addAction(historyAction);
    connect(historyAction, &QAction::triggered, this, [this] {
        QCborMap active;
        for (auto v : state().documentRecords)
            if (v.toMap().value("id").toString() == state().activeDocument)
                active = v.toMap();
        auto *item = tree->currentItem();
        if (active.contains(QStringLiteral("model_supports"))) {
            commands.get("supports.edit")->trigger();
            return;
        }
        historyPanel->begin(active, item ? item->data(0, Qt::UserRole + 5).toString() : QString());
    });
    connect(historyPanel, &HistoryPanel::editingChanged, this, &MainWindow::refresh);
    for (auto pair :
         {std::pair{"extrude", "Extrude"}, std::pair{"revolve", "Revolve"},
          std::pair{"draft", "Draft"}, std::pair{"fillet", "Fillet"},
          std::pair{"chamfer", "Chamfer"}, std::pair{"hole", "Hole"}, std::pair{"rib", "Rib"},
          std::pair{"pattern", "LinearPattern"}, std::pair{"mirror", "Mirror"},
          std::pair{"circularPattern", "CircularPattern"}, std::pair{"thread", "CosmeticThread"},
          std::pair{"shell", "Shell"}, std::pair{"sweep", "Sweep"}, std::pair{"loft", "Loft"}})
        connect(commands.get(pair.first), &QAction::triggered, this,
                [this, pair] { featurePanel->begin(pair.second); });
    // SolidWorks exposes cuts as their own commands; they open the same PropertyManager.
    for (auto pair : {std::pair{"extrude.cut", "Extrude"}, std::pair{"revolve.cut", "Revolve"}})
        connect(commands.get(pair.first), &QAction::triggered, this, [this, pair] {
            featurePanel->begin(pair.second);
            if (featurePanel->active())
                if (auto *operation = featurePanel->findChild<QComboBox *>("featureOperation"))
                    operation->setCurrentText("Cut");
        });
    connect(featurePanel, &FeaturePanel::editingChanged, this, &MainWindow::refresh);
    connect(featurePanel, &FeaturePanel::requestManipulator, this,
            [this](QVector3D origin, QVector3D direction, double depthMM, bool reverse) {
                viewport->setExtrudeManipulator(origin, direction, depthMM, reverse);
            });
    connect(featurePanel, &FeaturePanel::requestDraftManipulator, this,
            [this](QVector3D origin, QVector3D normal, double angleDeg, double maximum) {
                viewport->setDraftManipulator(origin, normal, angleDeg, maximum);
            });
    connect(featurePanel, &FeaturePanel::clearManipulatorRequested, this,
            [this] { viewport->clearManipulators(); });
    connect(viewport, &Viewport::depthManipulatorMoved, featurePanel,
            &FeaturePanel::setDepthFromManipulator);
    connect(viewport, &Viewport::depthManipulatorReleased, featurePanel,
            &FeaturePanel::setDepthFinishedFromManipulator);
    connect(viewport, &Viewport::draftManipulatorMoved, featurePanel,
            &FeaturePanel::setDraftAngleFromManipulator);
    connect(viewport, &Viewport::draftManipulatorReleased, featurePanel,
            &FeaturePanel::setDraftAngleFinishedFromManipulator);
    connect(tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) {
        auto role6 = item->data(0, Qt::UserRole + 6).toString();
        if (role6.startsWith("spatial_sketch/")) {
            auto id = role6.mid(QString("spatial_sketch/").length());
            if (!sketchPanel->active())
                sketchPanel->begin3D(id);
            return;
        }
        if (role6.startsWith("derived_curve/")) {
            auto id = role6.mid(QString("derived_curve/").length());
            if (!featurePanel->active())
                featurePanel->begin({}, id);
            return;
        }
        auto id = item->data(0, Qt::UserRole + 5).toString();
        if (!id.isEmpty() && !sketchPanel->active()) {
            for (auto d : state().documentRecords)
                for (auto f : d.toMap().value("features").toArray())
                    if (f.toMap().value("id").toString() == id &&
                        f.toMap().value("kind").toString() == "Imported") {
                        commands.get("exchange")->trigger();
                        return;
                    }
            featurePanel->begin({}, id);
        }
    });
    auto *cancelFeature = new QAction(this);
    cancelFeature->setObjectName("cancelFeatureAction");
    cancelFeature->setEnabled(false);
    cancelFeature->setShortcut(QKeySequence(Qt::Key_Escape));
    addAction(cancelFeature);
    connect(cancelFeature, &QAction::triggered, this, [this] {
        if (drawingPanel->active())
            drawingPanel->discard();
        else if (assemblyPanel->active())
            assemblyPanel->discard();
        else if (historyPanel->active())
            historyPanel->discard();
        else if (featurePanel->active())
            featurePanel->discard();
    });
    connect(sketchPanel, &SketchPanel::editingChanged, this, &MainWindow::refresh);
    connect(sketchPanel, &SketchPanel::toolChanged, this, [this] { refreshCommandTabs(); });
    connect(sketchPanel, &SketchPanel::selectionChanged, this, [this] { refreshCommandTabs(); });
    buildInteractionUI(settingsFile);
    connect(client, &Client::changed, this, &MainWindow::refresh);
    connect(client, &Client::changed, this, [this] {
        if (!recoveryChecked && client->ready()) {
            recoveryChecked = true;
            if (settings->value("startup/offerRecovery", true).toBool())
                QTimer::singleShot(0, this, [this] { client->listRecoveries(); });
        }
    });
    connect(client, &Client::projectChanged, this, &MainWindow::refreshProjectUI);
    connect(client, &Client::meshChanged, this, [this](MeshPtr mesh) {
        viewport->setMesh(mesh);
        // A STEP/IGES file opened from File > Open is framed in the Isometric view, whatever
        // the previous document's camera was.
        if (mesh && frameOpenedFile) {
            frameOpenedFile = false;
            viewport->setView("Isometric");
        }
        if (mesh) {
            widthInput->setValue(mesh->maximum.x() - mesh->minimum.x());
            heightInput->setValue(mesh->maximum.y() - mesh->minimum.y());
            depthInput->setValue(mesh->maximum.z() - mesh->minimum.z());
        }
        rebuildTree();
        syncViewportSupports();
    });
    connect(client, &Client::measured, this, [this](QString text) { notice->setText(text); });
    connect(client, &Client::changed, this, &MainWindow::reportIntentChange);
    connect(viewport, &Viewport::selected, this, &MainWindow::choose);
    // Ctrl/Cmd or Shift adds an edge, vertex or face to the picks for Convert Entities;
    // a second click on the same one removes it.
    connect(viewport, &Viewport::selectionToggled, this, [this](Selection hit) {
        auto picks = viewport->picked();
        auto same = [&](const Selection &p) {
            return p.kind == hit.kind && p.occurrence == hit.occurrence &&
                   (hit.kind == "Edge"
                        ? Viewport::edgeKey(p.entity) == Viewport::edgeKey(hit.entity)
                        : p.entity == hit.entity);
        };
        auto found = std::find_if(picks.begin(), picks.end(), same);
        if (found != picks.end())
            picks.erase(found);
        else if (picks.size() < 32)
            picks.append(hit);
        viewport->setPicks(picks);
        notice->setText(
            QString("%1 edge/vertex/face pick(s) for Convert Entities").arg(picks.size()));
    });
    // Clicking sketch curves in 3D selects the sketch's FeatureManager row.
    connect(viewport, &Viewport::sketchPicked, this, [this](QString sketch) {
        if (auto *row = sketchTreeItem(sketch)) {
            tree->scrollToItem(row);
            tree->setCurrentItem(row);
        }
    });
    // SolidWorks shortcut menu: right-click selects what is under the cursor, then offers
    // view and evaluation commands. popup() keeps the event loop free.
    connect(viewport, &Viewport::contextRequested, this, [this](QPoint at, Selection hit) {
        if (!hit.kind.isEmpty())
            choose(hit);
        auto *menu = new QMenu(this);
        menu->setObjectName("viewportContextMenu");
        menu->setAttribute(Qt::WA_DeleteOnClose);
        auto addCommand = [&](QMenu *target, const char *id, QString text = {}) {
            if (auto *command = commands.get(id)) {
                auto *a =
                    target->addAction(command->icon(), text.isEmpty() ? command->text() : text);
                a->setEnabled(command->isEnabled());
                connect(a, &QAction::triggered, command, &QAction::trigger);
            }
        };
        // Sketch curves under the cursor get the SolidWorks sketch shortcuts first.
        auto sketch = viewport->pickSketch(viewport->mapFromGlobal(at));
        if (auto *row = sketch.isEmpty() ? nullptr : sketchTreeItem(sketch)) {
            viewport->setHighlightedSketch(sketch);
            // Rows nested under a feature (FeatureManager history role set) are absorbed.
            bool absorbed =
                row->parent() && !row->parent()->data(0, Qt::UserRole + 8).toString().isEmpty();
            tree->setCurrentItem(row);
            bool free = !sketchPanel->active() && !featurePanel->active() && client->ready() &&
                        !client->outstanding();
            auto *edit = menu->addAction(commands.get("sketch")->icon(), "Edit Sketch");
            edit->setObjectName("viewportEditSketch");
            edit->setEnabled(free);
            connect(edit, &QAction::triggered, this, [this, sketch] {
                if (auto *current = sketchTreeItem(sketch))
                    editTreeItem(current);
            });
            auto *hide = menu->addAction("Hide");
            hide->setObjectName("viewportHideSketch");
            hide->setEnabled(!sketchPanel->active());
            connect(hide, &QAction::triggered, this,
                    [this, sketch, absorbed] { setSketchShown(sketch, absorbed, false); });
            menu->addSeparator();
        }
        addCommand(menu, "fit", "Zoom to Fit");
        auto *orientation = menu->addMenu("View Orientation");
        for (auto id : {"view.Front", "view.Top", "view.Right", "view.Isometric"})
            addCommand(orientation, id);
        auto *style = menu->addMenu("Display Style");
        for (int i = 0; i < viewMode->count(); ++i) {
            auto text = viewMode->itemText(i);
            auto *a = style->addAction(text);
            a->setCheckable(true);
            a->setChecked(viewMode->currentText() == text);
            connect(a, &QAction::triggered, viewMode,
                    [this, text] { viewMode->setCurrentText(text); });
        }
        addCommand(menu, "sectionView");
        menu->addSeparator();
        if (!hit.kind.isEmpty()) {
            addCommand(menu, "measure", "Measure");
            addCommand(menu, "appearance.manage", "Appearance");
        }
        addCommand(menu, "massProperties");
        menu->popup(at);
    });
    connect(viewport, &Viewport::graphicsFailed, this,
            [this](QString reason) { notice->setText(reason); });
    arrangeSolidWorksMenus();
    restoreGeometry(settings->value("window/geometry").toByteArray());
    restoreState(settings->value("window/layout").toByteArray(), 1);
    refresh();
    client->start();
}
MainWindow::~MainWindow() = default;
void MainWindow::syncSketchCamera() {
    // Only an edited sketch owns the camera: the idle overlay still receives resize events,
    // which must not turn the model view Normal To the default (Front) plane.
    if (!sketchPanel || !sketchPanel->active() || !sketchPanel->isVisible())
        return;
    auto *canvas = sketchPanel->canvas();
    auto c = canvas->viewFrame().world(canvas->viewCenter());
    // SP-S: the camera frame is the plane's, or the view the user rotated to.
    viewport->lockToSketch(canvas->cameraFrame(),
                           QVector3D(float(c[0]), float(c[1]), float(c[2])) * 1000.f,
                           float(500. * canvas->height() / canvas->pixelsPerMetre()));
}
QString MainWindow::welcomeText() {
    return QStringLiteral(
        "<div style='color:#1e1e1e'><h2 style='font-weight:400'>Welcome</h2>"
        "<p style='color:#555'>Create a new document or continue earlier work.</p>"
        "<table cellspacing='18' align='center'><tr>"
        "<td align='center'><a href='new' style='text-decoration:none'><b>New</b></a><br>"
        "<span style='color:#666'>Part, Assembly or Drawing</span></td>"
        "<td align='center'><a href='open' style='text-decoration:none'><b>Open</b></a><br>"
        "<span style='color:#666'>Existing project</span></td>"
        "<td align='center'><a href='recover' style='text-decoration:none'><b>Recover</b></a><br>"
        "<span style='color:#666'>Unsaved work</span></td></tr></table></div>");
}
const WorkspaceState &MainWindow::state() const {
    return client->state();
}
void MainWindow::buildFrame() {
    auto *file = menuBar()->addMenu("&File");
    auto *view = menuBar()->addMenu("&View");
    auto *inspect = menuBar()->addMenu("&Inspect");
    auto *tools = menuBar()->addMenu("&Tools");
    auto add = [&](QString id, QString label, QMenu *menu, QKeySequence shortcut = {},
                   QString unavailable = {}) {
        auto *a = commands.add(this, id, label, shortcut.toString(), unavailable);
        menu->addAction(a);
        addAction(a);
        return a;
    };
    add("new", "New project", file, QKeySequence::New);
    add("open", "Open project", file, QKeySequence::Open);
    add("save", "Save", file, QKeySequence::Save);
    auto *load = add("reference", "Load reference box", file);
    connect(load, &QAction::triggered, this, [this] { client->loadReference(); });
    auto *instances = add("instances", "Load 100 reference instances", file);
    connect(instances, &QAction::triggered, this, [this] { client->loadReference(100); });
    auto *close = add("close", "Close", file, QKeySequence::Close);
    connect(close, &QAction::triggered, this, [this] {
        if (state().projectOpen) {
            if (confirmRecoverable("Close document"))
                client->closeDocument();
        } else
            client->closeReference();
    });
    add("sketch", "Sketch", tools, {}, "Requires Module 3 sketch implementation.");
    add("extrude", "Extruded Boss/Base", tools, {}, "Requires Module 4 feature implementation.");
    auto *fit = add("fit", "Zoom to fit", view, QKeySequence("F"));
    viewport = new Viewport(this);
    connect(fit, &QAction::triggered, this, [this] {
        if (state().projectOpen && sketchPanel && sketchPanel->isVisible())
            sketchPanel->canvas()->fit();
        else
            viewport->fit();
    });
    for (const auto &name : {"Isometric", "Front", "Top", "Right"}) {
        auto *a = add(QString("view.") + name, name, view);
        connect(a, &QAction::triggered, this, [this, name] {
            // SP-S: while sketching the standard views turn the sketch view, which the 3D
            // view follows.
            if (sketchPanel && sketchPanel->active() && sketchPanel->isVisible()) {
                auto [right, up] = Viewport::standardAxes(name);
                sketchPanel->canvas()->orientView({right.x(), right.y(), right.z()},
                                                  {up.x(), up.y(), up.z()});
            } else
                viewport->setView(name);
        });
    }
    auto *measure = add("measure", "Measure selection", inspect, QKeySequence("M"));
    connect(measure, &QAction::triggered, client, &Client::measure);
    auto *restart = add("restart", "Restart worker", tools);
    connect(restart, &QAction::triggered, client, &Client::restart);
    auto *query = add("outcome", "Query last operation outcome", tools);
    connect(query, &QAction::triggered, this,
            [this] { client->queryOperation(client->latestOperation()); });
    auto *toolbar = addToolBar("Workspace commands");
    toolbar->setObjectName("workspaceToolbar");
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    for (const auto &id : {"new", "open", "save", "fit", "measure"})
        toolbar->addAction(commands.get(id));
    search = new QLineEdit;
    search->setObjectName("commandSearch");
    search->setPlaceholderText("Find command…");
    search->setClearButtonEnabled(true);
    search->setMaximumWidth(340);
    search->setMinimumWidth(180);
    toolbar->addWidget(search);
    auto *results = new QMenu(search);
    connect(search, &QLineEdit::textEdited, this, [this, results](QString query) {
        results->clear();
        if (query.trimmed().isEmpty()) {
            results->hide();
            return;
        }
        for (auto *action : commands.all())
            if (commands.matches(action, query))
                results->addAction(action);
        if (!results->isEmpty())
            results->popup(search->mapToGlobal(QPoint(0, search->height())));
        search->setFocus();
    });
    auto *center = new QWidget;
    auto *layout = new QVBoxLayout(center);
    layout->setContentsMargins(0, 0, 0, 0);
    documents = new QTabBar;
    documents->setObjectName("documentTabs");
    documents->addTab("Welcome");
    documents->addTab("Reference scene");
    documents->setTabEnabled(1, false);
    auto *welcome = new QLabel(welcomeText());
    welcome->setAlignment(Qt::AlignCenter);
    welcome->setObjectName("welcomePanel");
    welcome->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    // SolidWorks Welcome dialog: each link runs the registered command of the same id.
    connect(welcome, &QLabel::linkActivated, this, [this](const QString &id) {
        if (auto *command = commands.get(id); command && command->isEnabled())
            command->trigger();
    });
    layout->addWidget(welcome, 1);
    layout->addWidget(viewport, 1);
    layout->addWidget(documents);
    setCentralWidget(center);
    connect(documents, &QTabBar::currentChanged, this, [this](int index) {
        if (syncing)
            return;
        if (state().projectOpen) {
            auto id = documents->tabData(index).toString();
            if (!id.isEmpty() && id != state().activeDocument)
                client->switchDocument(id);
            return;
        }
        viewport->setVisible(index == 1);
        findChild<QLabel *>("welcomePanel")->setVisible(index == 0);
    });
    auto *dock = new QDockWidget("Manager", this);
    dock->setObjectName("modelDock");
    dock->setMinimumWidth(300);
    auto *tabs = new QTabWidget;
    tabs->setObjectName("managerTabs");
    tree = new QTreeWidget;
    tree->setObjectName("modelTree");
    tree->setHeaderLabel("Reference model");
    tabs->addTab(tree, "Model");
    connect(tree, &QTreeWidget::itemSelectionChanged, this, [this] {
        if (syncing)
            return;
        auto items = tree->selectedItems();
        // The selected sketch row is highlighted in the graphics area.
        if (viewport)
            viewport->setHighlightedSketch(
                items.empty() ? QString() : items.first()->data(0, Qt::UserRole + 3).toString());
        if (!items.empty() && state().projectOpen) {
            auto id = items.first()->data(0, Qt::UserRole + 1).toString();
            if (!id.isEmpty() && id != state().activeDocument)
                client->switchDocument(id);
            else if (sketchPanel && !sketchPanel->active()) {
                auto sketch = items.first()->data(0, Qt::UserRole + 3).toString();
                if (!sketch.isEmpty())
                    sketchPanel->chooseSketch(sketch);
            }
            return;
        }
        if (!items.empty())
            choose(items.first()->data(0, Qt::UserRole).value<Selection>());
    });
    auto *properties = new QWidget;
    properties->setObjectName("referenceProperties");
    auto *form = new QFormLayout(properties);
    form->addRow(new QLabel("Temporary dimensions (mm)"));
    auto spin = [&](QString name, double value) {
        auto *s = new QDoubleSpinBox;
        s->setObjectName(name);
        s->setRange(1, 1000);
        s->setDecimals(2);
        s->setValue(value);
        return s;
    };
    widthInput = spin("widthInput", 10);
    heightInput = spin("heightInput", 20);
    depthInput = spin("depthInput", 30);
    form->addRow("Width", widthInput);
    form->addRow("Height", heightInput);
    form->addRow("Depth", depthInput);
    auto *preview = new QPushButton("Preview dimensions");
    preview->setObjectName("previewButton");
    form->addRow(preview);
    connect(preview, &QPushButton::clicked, this, [this] {
        client->previewReference(widthInput->value(), heightInput->value(), depthInput->value());
    });
    auto *cancel = new QPushButton("Cancel preview");
    cancel->setObjectName("cancelPreviewButton");
    form->addRow(cancel);
    connect(cancel, &QPushButton::clicked, client, &Client::cancelPreview);
    auto *accept = new QPushButton("Accept feature");
    accept->setEnabled(false);
    accept->setToolTip("Requires Module 4 feature transactions.");
    form->addRow(accept);
    tabs->addTab(properties, "Properties");
    dock->setWidget(tabs);
    addDockWidget(Qt::LeftDockWidgetArea, dock);
    view->addAction(dock->toggleViewAction());
    auto *resources = new QDockWidget("Resources", this);
    resources->setObjectName("resourcesDock");
    auto *info =
        new QLabel("Navigation\n\nMiddle drag to rotate\nCtrl + middle drag to pan\nShift + "
                   "middle drag or wheel to zoom\nAlt + drag to rotate on a trackpad\nF to "
                   "fit\n\nSketch editing\n\nSelect geometry for properties\nDouble-click to edit "
                   "a sketch\nEscape to leave a drawing tool");
    info->setMargin(12);
    resources->setWidget(info);
    addDockWidget(Qt::RightDockWidgetArea, resources);
    resources->hide();
    view->addAction(resources->toggleViewAction());
    // SolidWorks Heads-up View toolbar floats at the top centre of the graphics area.
    auto *controls = new QToolBar("Heads-up View", viewport);
    controls->setObjectName("viewportToolbar");
    controls->setIconSize({18, 18});
    controls->setToolButtonStyle(Qt::ToolButtonIconOnly);
    controls->setStyleSheet("QToolBar#viewportToolbar { background: rgba(250,250,250,215);"
                            " border: 1px solid #c4c8ce; border-radius: 4px; padding: 1px; }");
    viewport->setHeadsUpBar(controls);
    filter = new QComboBox;
    filter->setObjectName("selectionFilter");
    filter->addItems({"Face", "Edge", "Vertex", "Body", "Component", "Datum"});
    controls->addWidget(new QLabel(" Selection: "));
    controls->addWidget(filter);
    connect(filter, &QComboBox::currentTextChanged, viewport, &Viewport::setFilter);
    viewMode = new QComboBox;
    viewMode->setObjectName("viewMode");
    viewMode->addItems(
        {"Shaded with edges", "Shaded", "Hidden Lines Visible", "Wireframe", "Hidden edges"});
    controls->addWidget(new QLabel(" Display: "));
    controls->addWidget(viewMode);
    connect(viewMode, &QComboBox::currentTextChanged, viewport, &Viewport::setMode);
    auto *shadowsToggle = new QCheckBox("Shadows");
    shadowsToggle->setObjectName("viewShadows");
    controls->addWidget(shadowsToggle);
    connect(shadowsToggle, &QCheckBox::toggled, viewport, &Viewport::setShadows);
    notice = new QLabel("Load a reference box to inspect native geometry.");
    notice->setObjectName("notification");
    statusBar()->addWidget(notice, 1);
    status = new QLabel;
    status->setObjectName("workspaceStatus");
    statusBar()->addPermanentWidget(status);
}
void MainWindow::refresh() {
    const auto &s = state();
    bool idle = client->ready() && client->outstanding() == 0;
    for (auto id : {"new", "open", "recover"})
        if (commands.get(id))
            commands.get(id)->setEnabled(idle);
    commands.get("save")->setEnabled(s.projectOpen && idle);
    if (!s.projectOpen) {
        commands.get("save")->setToolTip(
            "Open or create a project before saving; reference scenes are temporary");
        commands.get("save")->setProperty(
            "unavailableReason",
            "Reference scenes are temporary; open or create a project to save");
    } else {
        commands.get("save")->setProperty("unavailableReason", QString());
        commands.get("save")->setToolTip("Publish a standalone project snapshot");
    }
    refreshCommandTabs();
    if (auto *cancelAction = findChild<QAction *>("cancelFeatureAction")) {
        bool panelActive = (drawingPanel && drawingPanel->active()) ||
                           (assemblyPanel && assemblyPanel->active()) ||
                           (historyPanel && historyPanel->active()) ||
                           (featurePanel && featurePanel->active());
        cancelAction->setEnabled(panelActive);
    }
    if (s.projectOpen) {
        refreshProjectUI();
        return;
    }
    if (sketchPanel) {
        sketchPanel->install({}, idle);
        sketchPanel->hide();
    }
    viewport->setContext("mm · Reference scene");
    commands.get("sketch")->setEnabled(false);
    findChild<QToolBar *>("viewportToolbar")->show();
    if (propertyPages)
        propertyPages->setCurrentIndex(0);
    if (documents->count() != 2 || documents->tabText(0) != "Welcome") {
        syncing = true;
        while (documents->count())
            documents->removeTab(0);
        documents->addTab("Welcome");
        documents->addTab("Reference scene");
        syncing = false;
    }
    documents->setEnabled(true);
    commands.get("close")->setText("Close reference");
    findChild<QLabel *>("welcomePanel")->setText(welcomeText());
    for (auto id : {"reference", "instances", "fit", "measure"})
        commands.get(id)->setEnabled(idle);
    for (auto id : {"document.new", "saveAs", "undo", "redo", "project.close"})
        if (commands.get(id))
            commands.get(id)->setEnabled(false);
    findChild<QLabel *>("welcomePanel")->setVisible(documents->currentIndex() == 0);
    viewport->setVisible(documents->currentIndex() == 1);
    status->setText(s.job + " · " + s.save);
    notice->setText(s.message);
    bool loaded = bool(client->mesh());
    documents->setTabEnabled(1, loaded);
    if (loaded && documents->currentIndex() != 1)
        documents->setCurrentIndex(1);
    if (!loaded)
        documents->setCurrentIndex(0);
    viewport->setStale(s.stale);
    viewport->setSelection(s.selection);
    commands.get("measure")->setEnabled(client->ready() && loaded && !s.stale &&
                                        !s.selection.empty());
    commands.get("close")->setEnabled(loaded);
    widthInput->setEnabled(loaded);
    heightInput->setEnabled(loaded);
    depthInput->setEnabled(loaded);
    syncing = true;
    for (auto *item : tree->findItems("*", Qt::MatchWildcard | Qt::MatchRecursive)) {
        item->setSelected(item->data(0, Qt::UserRole).value<Selection>() == s.selection &&
                          !s.selection.empty());
    }
    syncing = false;
}
void MainWindow::rebuildTree() {
    if (state().projectOpen) {
        refreshProjectUI();
        return;
    }
    syncing = true;
    tree->clear();
    if (auto mesh = client->mesh()) {
        auto *root = new QTreeWidgetItem(tree, {"Reference scene (temporary)"});
        for (const auto &instance : mesh->instances) {
            auto *body = new QTreeWidgetItem(root, {instance.id});
            body->setData(
                0, Qt::UserRole,
                QVariant::fromValue(Selection{"Body", "body/reference-box", instance.id}));
            for (const auto &face : mesh->faceIds) {
                auto *item = new QTreeWidgetItem(body, {face});
                item->setData(0, Qt::UserRole,
                              QVariant::fromValue(Selection{"Face", face, instance.id}));
            }
            for (const auto &edge : mesh->edgeIds) {
                auto *item = new QTreeWidgetItem(body, {edge});
                item->setData(0, Qt::UserRole,
                              QVariant::fromValue(Selection{"Edge", edge, instance.id}));
            }
        }
        root->setExpanded(true);
        if (mesh->instances.size() == 1)
            root->child(0)->setExpanded(true);
    }
    syncing = false;
}
void MainWindow::choose(const Selection &selection) {
    viewport->setPicks(selection.kind == "Edge" || selection.kind == "Vertex"
                           ? QList<Selection>{selection}
                           : QList<Selection>{});
    if (selection.kind == "DatumPlane" || selection.kind == "DatumAxis") {
        selectDatum(selection.entity);
        return;
    }
    selectedDatum.clear();
    // A vertex lives only in the picks: the workspace selection has faces, edges and bodies.
    client->select(selection.kind == "Vertex" ? Selection{} : selection);
}
void MainWindow::saveLayout() {
    settings->setValue("window/geometry", saveGeometry());
    settings->setValue("window/layout", saveState(1));
    settings->sync();
}
void MainWindow::closeEvent(QCloseEvent *event) {
    if (drawingPanel && drawingPanel->active()) {
        if (client->outstanding() ||
            QMessageBox::question(this, "Discard drawing draft?",
                                  "Discard uncommitted sheet/view/annotation changes?",
                                  QMessageBox::Discard | QMessageBox::Cancel,
                                  QMessageBox::Cancel) != QMessageBox::Discard) {
            event->ignore();
            return;
        }
        drawingPanel->discard();
        event->ignore();
        return;
    }
    if (assemblyPanel && assemblyPanel->active() && !client->outstanding()) {
        if (QMessageBox::question(this, "Discard assembly draft?",
                                  "Discard uncommitted occurrence/mate changes?",
                                  QMessageBox::Discard | QMessageBox::Cancel,
                                  QMessageBox::Cancel) != QMessageBox::Discard) {
            event->ignore();
            return;
        }
        assemblyPanel->discard();
    }
    if (historyPanel && historyPanel->active() && !client->outstanding()) {
        if (QMessageBox::question(this, "Discard history preview?",
                                  "Discard the uncommitted history preview before closing?",
                                  QMessageBox::Discard | QMessageBox::Cancel,
                                  QMessageBox::Cancel) != QMessageBox::Discard) {
            event->ignore();
            return;
        }
        historyPanel->discard();
    }
    if (featurePanel && featurePanel->active() && !client->outstanding()) {
        if (QMessageBox::question(this, "Discard feature draft?",
                                  "This feature has not been accepted. Discard before closing?",
                                  QMessageBox::Discard | QMessageBox::Cancel,
                                  QMessageBox::Cancel) != QMessageBox::Discard) {
            event->ignore();
            return;
        }
        featurePanel->discard();
    }
    if (sketchPanel && sketchPanel->active() && !client->outstanding()) {
        auto choice = QMessageBox::question(
            this, "Discard sketch draft?",
            "This sketch draft has not been accepted. Discard it before closing?",
            QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
        if (choice != QMessageBox::Discard) {
            event->ignore();
            return;
        }
        sketchPanel->discard();
    }
    if (state().projectOpen && client->outstanding()) {
        QMessageBox question(QMessageBox::Warning, "Operation outcome is uncertain",
                             "Closing now stops the worker. A pending operation may already be "
                             "durable. Recover and query its outcome on restart.",
                             QMessageBox::Cancel, this);
        auto *stop = question.addButton("Stop and keep recovery", QMessageBox::AcceptRole);
        question.exec();
        if (question.clickedButton() != stop) {
            event->ignore();
            return;
        }
    }
    if (state().projectOpen && !confirmRecoverable("Close application")) {
        event->ignore();
        return;
    }
    saveLayout();
    QMainWindow::closeEvent(event);
}
} // namespace cad
