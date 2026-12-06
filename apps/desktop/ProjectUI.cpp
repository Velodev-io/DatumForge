#include "FeaturePanel.hpp"
#include "MainWindow.hpp"
#include "SketchPanel.hpp"
#include "domain/Documents.hpp"
#include "model/Supports.hpp"
#include "protocol/Client.hpp"
#include "render/Viewport.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
namespace cad {
namespace {
struct NewDocument {
    QString type, name, units;
};
std::optional<NewDocument> askDocument(QWidget *parent) {
    QDialog dialog(parent);
    dialog.setWindowTitle("New document");
    dialog.setObjectName("newDocumentDialog");
    auto *form = new QFormLayout(&dialog);
    auto *type = new QComboBox;
    type->setObjectName("documentTypeInput");
    type->addItems({"Part", "Assembly", "Drawing"});
    auto *name = new QLineEdit("Untitled");
    name->setObjectName("documentNameInput");
    name->setMaxLength(128);
    auto *units = new QComboBox;
    units->setObjectName("documentUnitInput");
    units->addItems({"mm", "cm", "m", "in"});
    form->addRow("Type", type);
    form->addRow("Name", name);
    form->addRow("Display units", units);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    return NewDocument{type->currentText(), name->text(), units->currentText()};
}
QCborMap fields(std::initializer_list<std::pair<QString, QCborValue>> list) {
    QCborMap p;
    for (auto f : list)
        p.insert(f.first, f.second);
    return p;
}
} // namespace
bool MainWindow::confirmRecoverable(QString action) {
    if (!state().projectOpen || state().savedRevision == state().revision)
        return true;
    QMessageBox box(
        QMessageBox::Warning, action,
        QString("Revision %1 is recoverable but has not been explicitly saved. Keeping recovery "
                "does not change the saved file. Save first if you need a portable snapshot.")
            .arg(state().revision),
        QMessageBox::NoButton, this);
    box.setObjectName("unsavedProjectWarning");
    auto *keep = box.addButton("Keep recoverable", QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == keep;
}
void MainWindow::chooseSave(bool saveAs) {
    QString path = state().savedPath;
    if (saveAs || path.isEmpty())
        path = QFileDialog::getSaveFileName(
            this, saveAs ? "Save project as new identity" : "Save project", path,
            "CAD projects (*.cadproj)");
    if (!path.isEmpty()) {
        if (!path.endsWith(".cadproj", Qt::CaseInsensitive))
            path += ".cadproj";
        client->saveProject(path, saveAs);
    }
}
void MainWindow::openNeutral(QString path, QString format) {
    if (!client->ready() || client->outstanding())
        return;
    // Healing stays an explicit choice, as in Import; units come from the file.
    QMessageBox box(this);
    box.setObjectName("openNeutralHealing");
    box.setWindowTitle("Open " + format + " file");
    box.setText(QString("Open %1 as a new Part project?").arg(QFileInfo(path).fileName()));
    box.setInformativeText(
        "The geometry is imported as a solid body using the file's units. Choose explicit "
        "ShapeFix healing for sources that omit edge parameter curves (for example zoo.dev "
        "exports); without healing such sources are refused. History, names, colors, PMI and "
        "assembly structure are not imported.");
    auto *fix = box.addButton("Import with healing (Fix)", QMessageBox::AcceptRole);
    fix->setObjectName("openNeutralFix");
    auto *none = box.addButton("Import without healing", QMessageBox::AcceptRole);
    none->setObjectName("openNeutralNone");
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(fix);
    box.exec();
    auto *clicked = box.clickedButton();
    if (clicked != fix && clicked != none)
        return;
    auto name = QFileInfo(path).completeBaseName().trimmed().left(128);
    if (name.isEmpty())
        name = "Imported part";
    pendingOpen = PendingOpen{path, format, clicked == fix ? "Fix" : "None"};
    client->newProject("Part", name, "mm", state().projectOpen);
    if (!client->outstanding())
        pendingOpen.reset();
}
void MainWindow::continueOpen() {
    if (!pendingOpen || !pendingOpen->created || client->outstanding() || !state().projectOpen)
        return;
    auto open = *pendingOpen;
    pendingOpen.reset();
    client->importGeometry(open.path, open.format, "File", open.healing, {});
    // Show the import progress/report beside the new part, as the Import command does. The
    // exchange command's availability refreshes on this same change, so defer one turn.
    QTimer::singleShot(0, this, [this] {
        if (auto *exchange = commands.get("exchange"); exchange && exchange->isEnabled())
            exchange->trigger();
    });
}
void MainWindow::showRecoveries(QCborArray offers) {
    QStringList labels, ids;
    int invalid = 0;
    for (const auto &item : offers) {
        auto r = item.toMap();
        if (r.value("invalid").toBool()) {
            ++invalid;
            continue;
        }
        if (!r.value("newer_than_saved").toBool())
            continue;
        auto id = r.value("project_id").toString();
        ids.append(id);
        labels.append(QString("%1 · recoverable %2 · saved %3")
                          .arg(id)
                          .arg(r.value("revision").toInteger())
                          .arg(r.value("saved_revision").toInteger()));
    }
    if (labels.isEmpty()) {
        if (invalid)
            notice->setText("Some recovery files failed validation; use a verified saved project. "
                            "Originals were preserved.");
        return;
    }
    bool chosen = false;
    auto selection = QInputDialog::getItem(
        this, "Recover project",
        "Newer recoverable work is available. Cancel keeps every file unchanged.", labels, 0, false,
        &chosen);
    if (chosen && confirmRecoverable("Replace active project with recovery")) {
        if (state().projectOpen) {
            notice->setText("Close the current project before choosing a recovery version.");
            return;
        }
        client->recoverProject(ids.value(labels.indexOf(selection)));
    }
}
void MainWindow::buildProjectUI() {
    notice->setTextFormat(Qt::PlainText);
    status->setTextFormat(Qt::PlainText);
    auto *file = menuBar()->actions().first()->menu();
    auto *edit = menuBar()->addMenu("&Edit");
    auto add = [&](QString id, QString text, QMenu *menu, QKeySequence shortcut = {}) {
        auto *action = commands.add(this, id, text, shortcut.toString());
        menu->addAction(action);
        addAction(action);
        return action;
    };
    connect(commands.get("new"), &QAction::triggered, this, [this] {
        if (!confirmRecoverable("New project"))
            return;
        if (auto input = askDocument(this))
            client->newProject(input->type, input->name, input->units, state().projectOpen);
    });
    connect(commands.get("open"), &QAction::triggered, this, [this] {
        if (!confirmRecoverable("Open another project"))
            return;
        auto path = QFileDialog::getOpenFileName(
            this, "Open project or CAD file", {},
            "CAD files (*.cadproj *.step *.stp *.iges *.igs);;CAD projects (*.cadproj);;"
            "STEP (*.step *.stp);;IGES (*.iges *.igs)");
        if (path.isEmpty())
            return;
        auto suffix = QFileInfo(path).suffix().toLower();
        if (suffix == "step" || suffix == "stp")
            openNeutral(path, "STEP");
        else if (suffix == "iges" || suffix == "igs")
            openNeutral(path, "IGES");
        else
            client->inspectProject(path);
    });
    connect(client, &Client::jobFinished, this, [this](QString command, QString result) {
        if (!pendingOpen || command != "NewProject")
            return;
        if (result == "Succeeded") {
            pendingOpen->created = true;
            continueOpen();
        } else {
            pendingOpen.reset();
        }
    });
    connect(client, &Client::changed, this, [this] { continueOpen(); });
    connect(commands.get("save"), &QAction::triggered, this, [this] { chooseSave(); });
    connect(add("saveAs", "Save As…", file, QKeySequence::SaveAs), &QAction::triggered, this,
            [this] { chooseSave(true); });
    connect(add("document.new", "New document…", file), &QAction::triggered, this, [this] {
        if (auto input = askDocument(this))
            client->createDocument(input->type, input->name, input->units);
    });
    connect(add("project.close", "Close project", file), &QAction::triggered, this, [this] {
        if (confirmRecoverable("Close project"))
            client->closeProject();
    });
    connect(add("recover", "Review recovery…", file), &QAction::triggered, client,
            &Client::listRecoveries);
    connect(add("undo", "Undo", edit, QKeySequence::Undo), &QAction::triggered, this, [this] {
        if (sketchPanel && sketchPanel->active())
            sketchPanel->undoDraftEdit();
        else
            client->projectCommand("Undo");
    });
    connect(add("redo", "Redo", edit, QKeySequence::Redo), &QAction::triggered, this, [this] {
        if (sketchPanel && sketchPanel->active())
            sketchPanel->redoDraftEdit();
        else
            client->projectCommand("Redo");
    });
    auto *automatic = add("recoveryPreference", "Offer recovery on startup", edit);
    automatic->setCheckable(true);
    automatic->setChecked(settings->value("startup/offerRecovery", true).toBool());
    connect(automatic, &QAction::toggled, this, [this](bool enabled) {
        settings->setValue("startup/offerRecovery", enabled);
        settings->sync();
    });
    connect(client, &Client::recoveryOffers, this, &MainWindow::showRecoveries);
    connect(client, &Client::projectInspection, this, [this](QCborMap info) {
        QString choice = "Saved";
        if (info.value("recoverable_revision").toInteger() >
            info.value("saved_revision").toInteger()) {
            QMessageBox box(QMessageBox::Question, "Choose project version",
                            QString("Saved revision %1; recoverable revision %2. Choose the "
                                    "version to open; neither is overwritten by this choice.")
                                .arg(info.value("saved_revision").toInteger())
                                .arg(info.value("recoverable_revision").toInteger()),
                            QMessageBox::NoButton, this);
            auto *saved = box.addButton("Open saved", QMessageBox::AcceptRole);
            auto *recovered = box.addButton("Recover newer", QMessageBox::ActionRole);
            box.addButton(QMessageBox::Cancel);
            box.exec();
            if (box.clickedButton() == recovered)
                choice = "Recoverable";
            else if (box.clickedButton() != saved)
                return;
        }
        client->openProject(info.value("path").toString(), choice, state().projectOpen);
    });
    auto *properties = new QWidget;
    auto *form = new QFormLayout(properties);
    documentInfo = new QLabel;
    documentInfo->setTextFormat(Qt::PlainText);
    documentInfo->setWordWrap(true);
    form->addRow(documentInfo);
    documentName = new QLineEdit;
    documentName->setObjectName("documentNameEditor");
    form->addRow("Document name", documentName);
    auto *rename = new QPushButton("Rename document");
    rename->setObjectName("renameDocumentButton");
    form->addRow(rename);
    connect(rename, &QPushButton::clicked, this, [this] {
        client->projectCommand("RenameDocument", fields({{"name", documentName->text()}}));
    });
    documentUnits = new QComboBox;
    documentUnits->setObjectName("documentUnitsEditor");
    documentUnits->addItems({"mm", "cm", "m", "in"});
    form->addRow("Display units", documentUnits);
    auto *applyUnits = new QPushButton("Apply display units");
    form->addRow(applyUnits);
    connect(applyUnits, &QPushButton::clicked, this, [this] {
        client->projectCommand("SetDocumentUnits",
                               fields({{"units", documentUnits->currentText()}}));
    });
    parameterName = new QLineEdit("Depth");
    parameterName->setObjectName("parameterNameInput");
    parameterName->setMaxLength(64);
    parameterDimension = new QComboBox;
    parameterDimension->setObjectName("parameterDimensionInput");
    parameterDimension->addItems({"length", "angle", "mass", "scalar"});
    parameterUnit = new QComboBox;
    parameterUnit->setObjectName("parameterUnitInput");
    parameterValue = new QDoubleSpinBox;
    parameterValue->setObjectName("parameterValueInput");
    parameterValue->setDecimals(8);
    parameterValue->setRange(-1e9, 1e9);
    parameterValue->setValue(10);
    form->addRow("Parameter name", parameterName);
    form->addRow("Dimension", parameterDimension);
    form->addRow("Input unit", parameterUnit);
    form->addRow("Value", parameterValue);
    auto updateUnits = [this] {
        parameterUnit->clear();
        auto kind = parameterDimension->currentText();
        parameterUnit->addItems(kind == "length"  ? QStringList{"mm", "cm", "m", "in"}
                                : kind == "angle" ? QStringList{"deg", "rad"}
                                : kind == "mass"  ? QStringList{"kg", "g"}
                                                  : QStringList{"1"});
    };
    connect(parameterDimension, &QComboBox::currentTextChanged, this, updateUnits);
    updateUnits();
    auto *apply = new QPushButton("Set parameter");
    apply->setObjectName("setParameterButton");
    form->addRow(apply);
    connect(apply, &QPushButton::clicked, this, [this] {
        try {
            auto number = domain::toSI(parameterValue->value(), parameterDimension->currentText(),
                                       parameterUnit->currentText());
            client->projectCommand("SetParameter",
                                   fields({{"name", parameterName->text()},
                                           {"dimension", parameterDimension->currentText()},
                                           {"value_si", number}}));
        } catch (const domain::Error &error) {
            notice->setText(error.code + ": " + QString::fromUtf8(error.what()));
        }
    });
    auto *remove = new QPushButton("Remove parameter");
    form->addRow(remove);
    connect(remove, &QPushButton::clicked, this, [this] {
        client->projectCommand("RemoveParameter", fields({{"name", parameterName->text()}}));
    });
    auto *manager = findChild<QTabWidget *>("managerTabs");
    manager->addTab(properties, "Document");
    properties->setObjectName("documentProperties");
    properties->setEnabled(false);
}
void MainWindow::refreshProjectUI() {
    if (!state().projectOpen) {
        findChild<QWidget *>("documentProperties")->setEnabled(false);
        return;
    }
    auto &s = state();
    bool idle = client->ready() && client->outstanding() == 0;
    syncing = true;
    while (documents->count())
        documents->removeTab(0);
    QCborMap active;
    for (auto item : s.documentRecords) {
        auto d = item.toMap();
        auto id = d.value("id").toString();
        if (id == s.activeDocument)
            active = d;
        if (s.openDocuments.contains(id)) {
            int index = documents->addTab(d.value("name").toString());
            documents->setTabData(index, id);
            if (id == s.activeDocument)
                documents->setCurrentIndex(index);
        }
    }
    if (documents->count() == 0)
        documents->addTab("No open document");
    QByteArray projection = QCborValue(s.documentRecords).toCbor();
    projection += s.activeDocument.toUtf8();
    projection +=
        sketchPanel && sketchPanel->active() ? sketchPanel->sketchId().toUtf8() : QByteArray();
    if (projection != treeProjection) {
        QSet<QString> expanded, seen;
        QString selectedKey;
        for (auto *item : tree->findItems("*", Qt::MatchWildcard | Qt::MatchRecursive)) {
            auto key = item->data(0, Qt::UserRole + 2).toString();
            seen.insert(key);
            if (item->isExpanded())
                expanded.insert(key);
            if (item->isSelected())
                selectedKey = key;
        }
        if (treeActiveDocument != s.activeDocument) {
            selectedKey.clear();
            treeActiveDocument = s.activeDocument;
        }
        tree->clear();
        treeProjection = projection;
        tree->setHeaderLabel("Project documents");
        for (auto item : s.documentRecords) {
            auto d = item.toMap();
            auto *row = new QTreeWidgetItem(
                tree, {d.value("name").toString() + " (" + d.value("type").toString() + ")"});
            row->setData(0, Qt::UserRole + 1, d.value("id").toString());
            auto documentId = d.value("id").toString();
            row->setData(0, Qt::UserRole + 2, documentId);
            row->setSelected(selectedKey.isEmpty() ? documentId == s.activeDocument
                                                   : selectedKey == documentId);
            if (d.value("type").toString() == "Part") {
                auto *origin = new QTreeWidgetItem(row, {"Origin"});
                origin->setData(0, Qt::UserRole + 1, documentId);
                origin->setData(0, Qt::UserRole + 2, documentId + "/origin");
                for (auto name : {"XY", "XZ", "YZ"}) {
                    auto *plane = new QTreeWidgetItem(row, {QString(name) + " Plane"});
                    plane->setData(0, Qt::UserRole + 1, documentId);
                    plane->setData(0, Qt::UserRole + 2, documentId + "/" + name);
                    plane->setData(0, Qt::UserRole + 4, QString(name));
                    plane->setData(0, Qt::UserRole + 6, "principal/" + QString(name));
                }
                for (auto name : {"X", "Y", "Z"}) {
                    auto *axis = new QTreeWidgetItem(row, {QString(name) + " Axis"});
                    axis->setData(0, Qt::UserRole + 1, documentId);
                    axis->setData(0, Qt::UserRole + 2, documentId + "/axis/" + name);
                    axis->setData(0, Qt::UserRole + 6, "principal/" + QString(name));
                }
                if (d.contains(QStringLiteral("model_supports")))
                    for (auto &datum :
                         model::SupportDefinition::parse(d.value("model_supports").toMap())
                             .datums) {
                        auto outputs = datum.outputs();
                        for (int i = 0; i < outputs.size(); ++i) {
                            auto id = outputs[i];
                            auto *node = new QTreeWidgetItem(
                                row,
                                {datum.mode + " " +
                                 (datum.kind == "DatumPlane" ? "Plane " : "Axis ") + id.right(8) +
                                 (outputs.size() > 1
                                      ? QString(" (%1/%2)").arg(i + 1).arg(outputs.size())
                                      : QString())});
                            node->setData(0, Qt::UserRole + 1, documentId);
                            node->setData(0, Qt::UserRole + 2, id);
                            node->setData(0, Qt::UserRole + 6, id);
                            node->setSelected(selectedKey == id);
                        }
                    }
                bool hasDraft = false;
                for (auto value : d.value("sketches").toArray()) {
                    auto sketch = value.toMap();
                    auto id = sketch.value("id").toString();
                    bool editing =
                        sketchPanel && sketchPanel->active() && sketchPanel->sketchId() == id;
                    hasDraft |= editing;
                    auto *node = new QTreeWidgetItem(
                        row, {sketch.value("name").toString() + (editing ? " (editing)" : "")});
                    node->setIcon(0, commands.get("sketch")->icon());
                    node->setData(0, Qt::UserRole + 1, documentId);
                    node->setData(0, Qt::UserRole + 2, id);
                    node->setData(0, Qt::UserRole + 3, id);
                    node->setData(0, Qt::UserRole + 6, "sketch/" + id);
                    node->setSelected(selectedKey == id);
                }
                for (auto f : d.value("features").toArray()) {
                    auto feature = f.toMap();
                    auto *node = new QTreeWidgetItem(
                        row, {feature.value("name").toString() +
                              (feature.value("suppressed").toBool() ? " [Suppressed]" : QString()) +
                              (d.value("feature_status").toString() == "Stale" ? " [STALE]"
                                                                               : QString()) +
                              " (" + feature.value("kind").toString() + ")"});
                    node->setData(0, Qt::UserRole + 1, documentId);
                    node->setData(0, Qt::UserRole + 2, feature.value("id").toString());
                    node->setData(0, Qt::UserRole + 5, feature.value("id").toString());
                    node->setIcon(0, commands.get("extrude")->icon());
                }
                if (d.contains(QStringLiteral("modeling")))
                    for (auto v : d.value("modeling").toMap().value("intents").toArray()) {
                        auto intent = v.toMap();
                        auto id = intent.value("id").toString();
                        auto name = intent.value("name").toString();
                        auto kind = intent.value("kind").toString();
                        auto *node = new QTreeWidgetItem(
                            row, {name.isEmpty() ? kind : name + " (" + kind + ")"});
                        node->setData(0, Qt::UserRole + 1, documentId);
                        node->setData(0, Qt::UserRole + 2, id);
                        node->setData(0, Qt::UserRole + 5, id);
                        node->setIcon(
                            0, commands.get(kind == "Revolve" ? "revolve" : "extrude")->icon());
                    }
                if (sketchPanel && sketchPanel->active() && documentId == s.activeDocument &&
                    !hasDraft) {
                    auto *node =
                        new QTreeWidgetItem(row, {sketchPanel->sketchName() + " (editing)"});
                    node->setIcon(0, commands.get("sketch")->icon());
                    node->setData(0, Qt::UserRole + 1, documentId);
                    node->setData(0, Qt::UserRole + 2, sketchPanel->sketchId());
                }
            }
            if (d.value("type").toString() == "Assembly")
                for (auto v : d.value("assembly").toMap().value("occurrences").toArray()) {
                    auto o = v.toMap();
                    auto *node = new QTreeWidgetItem(
                        row, {o.value("name").toString() +
                              (o.value("grounded").toBool() ? " [Grounded]" : "") +
                              (o.value("suppressed").toBool() ? " [Suppressed]"
                               : o.value("unloaded").toBool() ? " [Unloaded]"
                               : o.value("hidden").toBool()   ? " [Hidden]"
                                                              : "")});
                    node->setData(0, Qt::UserRole + 1, documentId);
                    node->setData(0, Qt::UserRole + 2, o.value("id").toString());
                }
            for (auto parameter : d.value("parameters").toArray()) {
                auto p = parameter.toMap();
                auto unit = p.value("dimension").toString() == "length"
                                ? d.value("units").toString()
                            : p.value("dimension").toString() == "angle" ? "rad"
                            : p.value("dimension").toString() == "mass"  ? "kg"
                                                                         : "1";
                double value = p.value("value_si").toDouble() /
                               domain::toSI(1, p.value("dimension").toString(), unit);
                auto *field =
                    new QTreeWidgetItem(row, {p.value("name").toString() + " = " +
                                              QString::number(value, 'g', 10) + " " + unit});
                field->setData(0, Qt::UserRole + 1, d.value("id").toString());
            }
            row->setExpanded(!seen.contains(documentId) || expanded.contains(documentId));
        }
    }
    syncing = false;
    viewport->hide();
    findChild<QToolBar *>("viewportToolbar")->hide();
    auto *welcome = findChild<QLabel *>("welcomePanel");
    welcome->setText(active.isEmpty()
                         ? "<h2>No open document</h2><p>Choose a document from the model tree.</p>"
                         : "<h2>" + active.value("name").toString().toHtmlEscaped() + "</h2><p>" +
                               active.value("type").toString() + " document · " +
                               active.value("units").toString() +
                               "</p><p>Document parameters are editable. No sketch or solid "
                               "geometry has been created.</p>");
    welcome->show();
    if (!active.isEmpty() && s.phase == Phase::Ready && idle) {
        documentName->setText(active.value("name").toString());
        documentUnits->setCurrentText(active.value("units").toString());
    }
    documentInfo->setText(QString("Document revision %1\nParameters use typed SI storage; "
                                  "input/display units are explicit.")
                              .arg(active.value("revision").toInteger()));
    findChild<QWidget *>("documentProperties")->setEnabled(idle && !active.isEmpty());
    if (sketchPanel) {
        bool part = active.value("type").toString() == "Part";
        sketchPanel->install(active, idle);
        sketchPanel->setVisible(part);
        if (part)
            welcome->hide();
        bool editing = sketchPanel->active();
        commands.get("sketch")->setEnabled(idle && part && !editing);
        commands.get("sketch")->setProperty("unavailableReason",
                                            part ? QString() : QString("Select a Part document"));
        commands.get("sketch")->setToolTip(part ? "Create a planar sketch"
                                                : "Select a Part document");
        commands.get("restart")->setEnabled(!editing);
        tree->setEnabled(idle && !editing);
        if (editing) {
            documents->setEnabled(false);
            findChild<QWidget *>("documentProperties")->setEnabled(false);
        }
    }
    for (auto id : {"reference", "instances", "fit", "measure"}) {
        commands.get(id)->setEnabled(false);
        commands.get(id)->setToolTip("Close the project to inspect a temporary reference scene");
    }
    bool sketchVisible = sketchPanel && sketchPanel->isVisible();
    commands.get("fit")->setEnabled(sketchVisible);
    commands.get("fit")->setToolTip(sketchVisible ? "Fit sketch geometry" : "Select a sketch");
    for (auto id : {"save", "saveAs", "document.new", "project.close"})
        commands.get(id)->setEnabled(idle);
    commands.get("close")->setEnabled(idle && !active.isEmpty());
    commands.get("close")->setText("Close document");
    commands.get("undo")->setEnabled(idle && s.canUndo);
    commands.get("redo")->setEnabled(idle && s.canRedo);
    bool draft = sketchPanel && sketchPanel->active();
    status->setText(!idle                           ? "Working…"
                    : draft                         ? "Sketch draft"
                    : s.savedRevision == s.revision ? "Saved"
                                                    : "Unsaved · Recovery available");
    status->setToolTip(s.save + "\n" + s.message);
    notice->setText(s.phase == Phase::Failed ? s.message
                    : draft                  ? "Editing " + sketchPanel->sketchName()
                                             : QString());
    notice->setToolTip(s.message);
    if (sketchPanel && sketchPanel->active()) {
        for (auto id : {
                 "new",
                 "open",
                 "save",
                 "saveAs",
                 "document.new",
                 "project.close",
                 "close",
             })
            commands.get(id)->setEnabled(false);
        commands.get("undo")->setEnabled(idle && sketchPanel->canUndoDraft());
        commands.get("redo")->setEnabled(idle && sketchPanel->canRedoDraft());
        documents->setEnabled(false);
    } else
        documents->setEnabled(idle);
    refreshCommandTabs();
}
} // namespace cad
