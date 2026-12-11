#include "SketchPanel.hpp"
#include "domain/Documents.hpp"
#include "sketch/LineEditing.hpp"
#include <QSignalBlocker>
namespace cad {
namespace {
// Request fields measured in the document's length unit, and in degrees.
const QStringList lengthKeys{"radius",   "distance", "distance1", "distance2",
                             "spacing1", "spacing2", "center_x",  "center_y",
                             "delta_x",  "delta_y",  "base_x",    "base_y"};
const QStringList angleKeys{"angle", "angle1", "angle2", "spacing", "sweep"};
bool lineOnly(const QString &mode) {
    return sketch::lineEditModes().contains(mode);
}
// Modes whose selection is a list of entities rather than a source and boundaries.
bool entityList(const QString &mode) {
    return QStringList{"Linear pattern", "Circular pattern", "Mirror", "Dynamic mirror", "Move",
                       "Copy",           "Rotate",           "Scale"}
        .contains(mode);
}
// The parameters each mode sends, in addition to its selection.
QStringList parameters(const QString &mode, const QString &chamferMethod, bool equalSpacing) {
    if (mode == "Fillet")
        return {"radius", "shared_radius"};
    if (mode == "Chamfer") {
        if (chamferMethod == "Unequal distance")
            return {"distance1", "distance2"};
        if (chamferMethod == "Angle distance")
            return {"distance1", "angle"};
        return {"distance"};
    }
    if (mode == "Offset entities")
        return {"distance", "reverse", "bidirectional", "make_construction"};
    if (mode == "Linear pattern")
        return {"count1", "spacing1", "angle1", "count2", "spacing2", "angle2"};
    if (mode == "Circular pattern") {
        QStringList keys{"center_x", "center_y", "count", "sweep", "equal_spacing"};
        if (!equalSpacing)
            keys.append("spacing");
        return keys;
    }
    if (mode == "Mirror" || mode == "Dynamic mirror")
        return {"copy"};
    if (mode == "Move" || mode == "Copy")
        return {"delta_x", "delta_y"};
    if (mode == "Rotate")
        return {"center_x", "center_y", "angle", "copy"};
    if (mode == "Scale")
        return {"base_x", "base_y", "factor", "copy"};
    return {};
}
} // namespace

QStringList SketchPanel::editOperationModes(const QString &family) {
    if (family == "Fillet")
        return {"Fillet", "Chamfer"};
    if (family == "Offset")
        return {"Offset entities"};
    if (family == "Mirror")
        return {"Mirror", "Dynamic mirror"};
    if (family == "Pattern")
        return {"Linear pattern", "Circular pattern"};
    if (family == "Move")
        return {"Move", "Copy", "Rotate", "Scale"};
    // Trim Entities: the straight-line methods, Power trim and Corner.
    auto modes = sketch::lineEditModes();
    modes << "Power trim" << "Corner";
    return modes;
}

void SketchPanel::beginEditOperation(const QString &family, const QString &mode) {
    guard([&] {
        domain::check(editing && !is3D && !draft.empty(), "InvalidInput",
                      "Edit a sketch before using a sketch tool");
        auto modes = editOperationModes(family);
        domain::check(QStringList{"Fillet", "Offset", "Mirror", "Pattern", "Move"}.contains(family),
                      "InvalidInput", "Unknown sketch editing operation");
        domain::check(mode.isEmpty() || modes.contains(mode), "InvalidInput",
                      "Unknown sketch editing method");
        clearLineEdit();
        // Selection happens on the canvas, so the operation runs under Select / drag.
        if (tool->currentText() != "Select / drag")
            setTool("Select / drag");
        editOperation = family;
        {
            // Mirror keeps the original by default; Rotate and Scale move it.
            QSignalBlocker copy(editChecks["copy"]);
            editChecks["copy"]->setChecked(family == "Mirror");
            QSignalBlocker block(lineEditMode);
            lineEditMode->clear();
            lineEditMode->addItems(modes);
            if (!mode.isEmpty())
                lineEditMode->setCurrentText(mode);
        }
        refreshLineEdit();
        takeEditSelection();
        context->setText(lineEditGroup->title() +
                         " · select geometry, set the options, then Preview");
    });
}

// Fills the operation's entities from the selection, in click order. Mirror takes the
// centerline (or else the last selected line) as the line to mirror about.
void SketchPanel::takeEditSelection() {
    if (editOperation.isEmpty() || !lineEditBefore.empty())
        return;
    auto ids = relationSelectionOrder;
    bool previous = syncing;
    syncing = true;
    auto mode = lineEditMode->currentText();
    if (mode == "Mirror" || mode == "Dynamic mirror") {
        QString axis;
        for (auto id : ids) {
            auto &e = current().entity(id);
            if (e.kind == "Line" && (axis.isEmpty() || e.construction))
                axis = id;
        }
        if (!axis.isEmpty()) {
            int at = editMirrorLine->findData(axis);
            if (at >= 0)
                editMirrorLine->setCurrentIndex(at);
            ids.removeAll(axis);
        }
    }
    if (!ids.isEmpty()) {
        int at = lineEditSource->findData(ids.front());
        if (at >= 0)
            lineEditSource->setCurrentIndex(at);
    }
    for (int i = 0; i < lineEditBoundaries->count(); ++i) {
        auto *item = lineEditBoundaries->item(i);
        item->setSelected(ids.mid(1).contains(item->data(Qt::UserRole).toString()));
    }
    syncing = previous;
    layoutSketchEdit();
}

// Shows only the rows the current mode uses and names them as SOLIDWORKS does.
void SketchPanel::layoutSketchEdit() {
    auto *form = qobject_cast<QFormLayout *>(lineEditGroup->layout());
    if (!form)
        return;
    auto mode = lineEditMode->currentText();
    bool trim = editOperation.isEmpty();
    lineEditGroup->setTitle(trim                         ? QString("Trim / extend lines")
                            : editOperation == "Fillet"  ? QString("Sketch Fillet / Chamfer")
                            : editOperation == "Offset"  ? QString("Offset Entities")
                            : editOperation == "Mirror"  ? QString("Mirror Entities")
                            : editOperation == "Pattern" ? QString("Sketch Pattern")
                                                         : QString("Move Entities"));
    auto label = [&](QWidget *field, QString text) {
        if (auto *l = qobject_cast<QLabel *>(form->labelForField(field)))
            l->setText(text);
    };
    bool list = entityList(mode);
    label(lineEditSource, lineOnly(mode)              ? "Line"
                          : list                      ? "Entities to " + mode.toLower()
                          : mode == "Fillet"          ? "First entity or corner point"
                          : mode == "Offset entities" ? "Entity to offset"
                                                      : "First entity");
    label(lineEditBoundaries, lineOnly(mode) || mode == "Power trim"
                                  ? "Boundaries (select to toggle)"
                              : list                      ? "More entities (select to toggle)"
                              : mode == "Offset entities" ? "Chain (select to toggle)"
                                                          : "Second entity");
    lineEditHelp->setText(
        lineOnly(mode) || mode == "Power trim"
            ? "Choose a curve and boundaries, then click the part to trim on the canvas. Empty "
              "boundaries use all curves; edit rectangle/slot members as a group."
        : mode == "Corner" ? "Choose two curves, then click the part of each to keep."
        : list ? "Select the entities on the canvas (Ctrl/Cmd-click adds), set the options, then "
                 "Preview."
               : "Select the entities on the canvas (Ctrl/Cmd-click adds) or in the lists, set "
                 "the options, then Preview.");
    bool picks = lineOnly(mode) || mode == "Power trim" || mode == "Corner";
    form->setRowVisible(lineEditX, picks);
    form->setRowVisible(lineEditY, picks);
    form->setRowVisible(editPick2X, mode == "Corner");
    form->setRowVisible(editPick2Y, mode == "Corner");
    form->setRowVisible(editMirrorLine, mode == "Mirror" || mode == "Dynamic mirror");
    form->setRowVisible(editMethod, mode == "Chamfer");
    form->setRowVisible(editCaps,
                        mode == "Offset entities" && editChecks["bidirectional"]->isChecked());
    auto shown =
        parameters(mode, editMethod->currentText(), editChecks["equal_spacing"]->isChecked());
    for (auto [key, field] : editNumbers.asKeyValueRange())
        form->setRowVisible(field, shown.contains(key));
    for (auto [key, check] : editChecks.asKeyValueRange())
        form->setRowVisible(check, shown.contains(key));
    lineEditPreview->setText(trim ? "Preview line edit" : "Preview " + mode.toLower());
}

void SketchPanel::clearLineEdit() {
    bool pending = !lineEditBefore.empty();
    lineEditBefore.clear();
    lineEditCandidate.clear();
    lineEditDisclosure->clear();
    lineEditConsent->setChecked(false);
    lineEditApply->setEnabled(false);
    if (pending) {
        client->discardSketchPreview();
        if (editing && !draft.empty())
            view->showSketch(current(), selectedId, true);
    }
}
void SketchPanel::refreshLineEdit() {
    QSignalBlocker sourceBlock(lineEditSource), boundaryBlock(lineEditBoundaries),
        mirrorBlock(editMirrorLine), modeBlock(lineEditMode);
    if (!editing)
        editOperation.clear();
    // Trim / extend shows the Trim Entities methods; an operation shows its own.
    auto modes = editOperationModes(editOperation);
    QStringList present;
    for (int i = 0; i < lineEditMode->count(); ++i)
        present.append(lineEditMode->itemText(i));
    if (present != modes) {
        auto mode = lineEditMode->currentText();
        lineEditMode->clear();
        lineEditMode->addItems(modes);
        if (modes.contains(mode))
            lineEditMode->setCurrentText(mode);
    }
    auto mode = lineEditMode->currentText();
    auto source = lineEditSource->currentData().toString();
    auto axis = editMirrorLine->currentData().toString();
    QStringList boundaries;
    for (auto *item : lineEditBoundaries->selectedItems())
        boundaries.append(item->data(Qt::UserRole).toString());
    lineEditSource->clear();
    lineEditBoundaries->clear();
    editMirrorLine->clear();
    bool points =
        mode == "Fillet" || mode == "Move" || mode == "Copy" || mode == "Rotate" || mode == "Scale";
    if (!(editing ? draft : accepted).empty()) {
        int number = 0;
        for (auto &e : current().entities) {
            ++number;
            auto label = e.kind + " " + QString::number(number);
            if (e.kind == "Line")
                editMirrorLine->addItem(label, e.id);
            if (e.kind == "Point" && !points)
                continue;
            if (!lineOnly(mode) || e.kind == "Line")
                lineEditSource->addItem(label, e.id);
            if (e.kind == "Point" && lineOnly(mode))
                continue;
            auto *item = new QListWidgetItem(label, lineEditBoundaries);
            item->setData(Qt::UserRole, e.id);
            item->setToolTip(e.id);
            item->setSelected(boundaries.contains(e.id));
        }
    }
    int at = lineEditSource->findData(source);
    if (at >= 0)
        lineEditSource->setCurrentIndex(at);
    at = editMirrorLine->findData(axis);
    if (at >= 0)
        editMirrorLine->setCurrentIndex(at);
    lineEditGroup->setVisible(editing &&
                              (tool->currentText() == "Trim / extend" || !editOperation.isEmpty()));
    lineEditPreview->setEnabled(editing);
    if (lineEditCandidate.empty())
        lineEditApply->setEnabled(false);
    layoutSketchEdit();
}

// The worker request for the current mode: the selection, picks and visible parameters.
QCborMap SketchPanel::sketchEditRequest() const {
    auto mode = lineEditMode->currentText();
    auto units = property("units").toString();
    auto read = [&](QLineEdit *field, const QString &name) {
        bool ok = false;
        double value = field->text().toDouble(&ok);
        domain::check(ok && std::isfinite(value), "InvalidInput",
                      "Numeric " + name.toLower() + " required");
        return value;
    };
    QCborMap request{{QStringLiteral("mode"), mode}};
    auto source = lineEditSource->currentData().toString();
    QCborArray more;
    for (int i = 0; i < lineEditBoundaries->count(); ++i)
        if (lineEditBoundaries->item(i)->isSelected())
            more.append(lineEditBoundaries->item(i)->data(Qt::UserRole).toString());
    if (entityList(mode)) {
        QCborArray entities;
        if (!source.isEmpty())
            entities.append(source);
        for (auto value : more)
            if (value.toString() != source)
                entities.append(value);
        domain::check(!entities.isEmpty(), "InvalidInput", "Select the entities first");
        request.insert(QStringLiteral("entities"), entities);
    } else {
        domain::check(!source.isEmpty(), "InvalidInput", "Select the entity first");
        request.insert(QStringLiteral("source"), source);
        if (mode == "Offset entities") {
            if (!more.isEmpty()) {
                QCborArray chain{source};
                for (auto value : more)
                    if (value.toString() != source)
                        chain.append(value);
                request.insert(QStringLiteral("chain"), chain);
            }
        } else if (mode == "Fillet" || mode == "Chamfer") {
            if (!more.isEmpty())
                request.insert(QStringLiteral("boundaries"), more);
        } else {
            request.insert(QStringLiteral("boundaries"), more);
        }
    }
    if (lineOnly(mode) || mode == "Power trim" || mode == "Corner") {
        request.insert(QStringLiteral("pick_x"),
                       domain::toSI(read(lineEditX, "Pick X"), "length", units));
        request.insert(QStringLiteral("pick_y"),
                       domain::toSI(read(lineEditY, "Pick Y"), "length", units));
    }
    if (mode == "Corner") {
        request.insert(QStringLiteral("pick2_x"),
                       domain::toSI(read(editPick2X, "Second pick X"), "length", units));
        request.insert(QStringLiteral("pick2_y"),
                       domain::toSI(read(editPick2Y, "Second pick Y"), "length", units));
    }
    if (mode == "Mirror" || mode == "Dynamic mirror") {
        auto axis = editMirrorLine->currentData().toString();
        domain::check(!axis.isEmpty(), "InvalidInput", "Choose the line to mirror about");
        request.insert(QStringLiteral("mirror_line"), axis);
    }
    if (mode == "Chamfer")
        request.insert(QStringLiteral("method"), editMethod->currentText());
    if (mode == "Offset entities" && editChecks["bidirectional"]->isChecked())
        request.insert(QStringLiteral("cap_ends"), editCaps->currentText());
    for (auto key :
         parameters(mode, editMethod->currentText(), editChecks["equal_spacing"]->isChecked())) {
        if (auto *check = editChecks.value(key)) {
            request.insert(key, check->isChecked());
            continue;
        }
        auto *field = editNumbers.value(key);
        auto name = qobject_cast<QLabel *>(
            qobject_cast<QFormLayout *>(lineEditGroup->layout())->labelForField(field));
        double value = read(field, name ? name->text() : key);
        if (lengthKeys.contains(key))
            value = domain::toSI(value, "length", units);
        else if (angleKeys.contains(key))
            value = domain::toSI(value, "angle", "deg");
        // A circular pattern's total angle has its own field (default 360 degrees).
        request.insert(key == "sweep" ? QString("angle") : key, value);
    }
    return request;
}

void SketchPanel::requestLineEdit() {
    domain::check(editing && !committing && client->ready(), "InvalidInput",
                  "Edit a sketch before trimming");
    auto edit = sketchEditRequest();
    clearLineEdit();
    lineEditBefore = sketch::encode(draft);
    client->projectCommand(
        "PreviewSketchEdit",
        sketch::fields({{"sketches", lineEditBefore}, {"sketch", current().id}, {"edit", edit}}));
}
} // namespace cad
