#include "SketchPanel.hpp"
#include "domain/Documents.hpp"
#include "sketch/LineEditing.hpp"
#include <QLocale>
#include <QSignalBlocker>
#include <QTimer>
namespace cad {
namespace {
QString preciseNumber(double value) {
    auto locale = QLocale::c();
    locale.setNumberOptions(QLocale::OmitGroupSeparator);
    return locale.toString(value, 'g', QLocale::FloatingPointShortest);
}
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
        return {"radius", "shared_radius", "keep_corner"};
    if (mode == "Chamfer") {
        if (chamferMethod == "Unequal distance")
            return {"distance1", "distance2"};
        if (chamferMethod == "Angle distance")
            return {"distance1", "angle"};
        return {"distance"};
    }
    if (mode == "Offset entities")
        return {"distance", "select_chain", "reverse", "bidirectional", "make_construction"};
    if (mode == "Linear pattern")
        return {"count1", "spacing1", "angle1", "count2", "spacing2", "angle2", "display_count"};
    if (mode == "Circular pattern") {
        QStringList keys{"center_x", "center_y",      "count",
                         "sweep",    "equal_spacing", "display_count"};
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
        // Dynamic Mirror with one line selected turns mirroring while drawing on about it;
        // the command again turns it off (T3 Tutorial 2 step 5, T5 p. 7 step 14).
        if (mode == "Dynamic mirror") {
            if (!dynamicMirrorLine.isEmpty()) {
                dynamicMirrorLine.clear();
                dynamicMirrorPending.clear();
                view->setDynamicMirrorLine({});
                context->setText("Dynamic Mirror off");
                return;
            }
            auto ids = relationSelectionOrder;
            if (ids.isEmpty() && !selectedId.isEmpty())
                ids.append(selectedId);
            if (ids.size() == 1 && current().entity(ids.front()).kind == "Line") {
                clearLineEdit();
                dynamicMirrorLine = ids.front();
                dynamicMirrorPending.clear();
                view->setDynamicMirrorLine(dynamicMirrorLine);
                context->setText("Dynamic Mirror on · what you draw is mirrored about the "
                                 "selected line; Dynamic Mirror again turns it off");
                return;
            }
        }
        clearLineEdit();
        patternRecord.clear();
        patternSkip.clear();
        lineEditMode->setEnabled(true);
        // Selection happens on the canvas, so the operation runs under Select / drag.
        if (tool->currentText() != "Select / drag")
            setTool("Select / drag");
        editOperation = family;
        {
            // Mirror keeps the original by default; Rotate and Scale move it.
            QSignalBlocker copy(editChecks["copy"]), shown(editChecks["display_count"]);
            editChecks["copy"]->setChecked(family == "Mirror");
            editChecks["display_count"]->setChecked(true);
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
    lineEditGroup->setTitle(
        trim                        ? QString("Trim / extend lines")
        : editOperation == "Fillet" ? QString("Sketch Fillet / Chamfer")
        : editOperation == "Offset" ? QString("Offset Entities")
        : editOperation == "Mirror" ? QString("Mirror Entities")
        : editOperation == "Pattern"
            ? QString(patternRecord.isEmpty() ? "Sketch Pattern" : "Edit Sketch Pattern")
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
    // An edited pattern keeps its seeds; Instances to Skip is a pattern option.
    form->setRowVisible(lineEditSource, patternRecord.isEmpty());
    form->setRowVisible(lineEditBoundaries, patternRecord.isEmpty());
    form->setRowVisible(editSkip, mode == "Linear pattern" || mode == "Circular pattern");
    refreshSkipList();
    auto shown =
        parameters(mode, editMethod->currentText(), editChecks["equal_spacing"]->isChecked());
    for (auto [key, field] : editNumbers.asKeyValueRange())
        form->setRowVisible(field, shown.contains(key));
    for (auto [key, check] : editChecks.asKeyValueRange())
        form->setRowVisible(check, shown.contains(key));
    lineEditPreview->setText(trim ? "Preview line edit" : "Preview " + mode.toLower());
}

void SketchPanel::clearLineEdit() {
    if (!powerMoveEnd.isEmpty()) {
        powerMoveLine.clear();
        powerMoveEnd.clear();
        view->setInputAnchor(std::nullopt);
    }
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
    if (!editing) {
        editOperation.clear();
        patternRecord.clear();
        patternSkip.clear();
        lineEditMode->setEnabled(true);
    }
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
            bool closestCurve =
                mode == "Trim to closest" && (e.kind == "Circle" || e.kind == "Arc");
            if (!lineOnly(mode) || e.kind == "Line" || closestCurve)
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
    bool pattern = mode == "Linear pattern" || mode == "Circular pattern";
    if (pattern) {
        // Instances to Skip, in range of the counts being sent.
        auto skip = skippedInstances();
        QCborArray indices;
        for (auto index : skip)
            indices.append(index);
        request.insert(QStringLiteral("skip"), indices);
    }
    if (pattern && !patternRecord.isEmpty()) {
        // Edit Sketch Pattern: the record keeps its seeds; only the parameters change.
        request.insert(QStringLiteral("mode"), QStringLiteral("Edit pattern"));
        request.insert(QStringLiteral("edit"), patternRecord);
    }
    auto source = lineEditSource->currentData().toString();
    QCborArray more;
    for (int i = 0; i < lineEditBoundaries->count(); ++i)
        if (lineEditBoundaries->item(i)->isSelected())
            more.append(lineEditBoundaries->item(i)->data(Qt::UserRole).toString());
    // An edited pattern's stored definition supplies its seeds.
    if (entityList(mode) && patternRecord.isEmpty()) {
        QCborArray entities;
        if (!source.isEmpty())
            entities.append(source);
        for (auto value : more)
            if (value.toString() != source)
                entities.append(value);
        domain::check(!entities.isEmpty(), "InvalidInput", "Select the entities first");
        request.insert(QStringLiteral("entities"), entities);
    } else if (!entityList(mode)) {
        domain::check(!source.isEmpty(), "InvalidInput", "Select the entity first");
        request.insert(QStringLiteral("source"), source);
        if (mode == "Offset entities") {
            if (!more.isEmpty()) {
                QCborArray chain{source};
                for (auto value : more)
                    if (value.toString() != source)
                        chain.append(value);
                request.insert(QStringLiteral("chain"), chain);
            } else if (editChecks["select_chain"]->isChecked()) {
                // Select chain: one entity picked offsets every curve joined to it end to end.
                request.insert(QStringLiteral("chain"), true);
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
        // Select chain is sent above as the chain itself.
        if (key == "select_chain")
            continue;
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

void SketchPanel::requestLineEdit(QCborMap edit) {
    domain::check(editing && !committing && client->ready(), "InvalidInput",
                  "Edit a sketch before trimming");
    if (edit.isEmpty())
        edit = sketchEditRequest();
    clearLineEdit();
    lineEditBefore = sketch::encode(draft);
    client->projectCommand(
        "PreviewSketchEdit",
        sketch::fields({{"sketches", lineEditBefore}, {"sketch", current().id}, {"edit", edit}}));
}

// Sends the Dynamic Mirror preview of the curves drawn since the last one, once the worker
// and the automatic relations are idle; the preview is applied when it arrives.
void SketchPanel::sendDynamicMirror() {
    if (!editing || dynamicMirrorLine.isEmpty() || dynamicMirrorPending.isEmpty()) {
        dynamicMirrorPending.clear();
        return;
    }
    if (!client->ready() || client->outstanding() || inferencePending || committing ||
        !lineEditBefore.empty()) {
        if (++dynamicMirrorWait < 500)
            QTimer::singleShot(10, this, [this] { sendDynamicMirror(); });
        return;
    }
    dynamicMirrorWait = 0;
    QCborArray entities;
    for (auto &id : std::exchange(dynamicMirrorPending, {}))
        if (std::any_of(current().entities.begin(), current().entities.end(),
                        [&](auto &e) { return e.id == id; }))
            entities.append(id);
    if (entities.empty())
        return;
    guard([&] {
        requestLineEdit(sketch::fields({{"mode", "Dynamic mirror"},
                                        {"entities", entities},
                                        {"mirror_line", dynamicMirrorLine}}));
        dynamicMirrorRequest = true;
    });
}

// The instance count the pattern fields describe, or 0 when they are not valid counts.
int SketchPanel::patternTotal() const {
    auto count = [&](const char *key) {
        bool ok = false;
        int value = editNumbers.value(key)->text().toInt(&ok);
        return ok && value >= 1 && value <= 64 ? value : 0;
    };
    auto mode = lineEditMode->currentText();
    if (mode == "Linear pattern") {
        int total = count("count1") * count("count2");
        return total <= 64 ? total : 0;
    }
    return mode == "Circular pattern" ? count("count") : 0;
}

QList<int> SketchPanel::skippedInstances() const {
    QList<int> skip;
    int total = patternTotal();
    for (auto index : patternSkip)
        if (index >= 1 && index < total)
            skip.append(index);
    std::sort(skip.begin(), skip.end());
    return skip;
}

// Lists every instance but the seed, checked when kept, as SOLIDWORKS numbers them: (i, j)
// in a linear pattern, k in a circular one.
void SketchPanel::refreshSkipList() {
    if (!editSkip)
        return;
    bool previous = syncing;
    syncing = true;
    editSkip->clear();
    auto mode = lineEditMode->currentText();
    int total = patternTotal();
    bool ok = false;
    int count2 = editNumbers.value("count2")->text().toInt(&ok);
    for (int index = 1; index < total; ++index) {
        auto label =
            mode == "Linear pattern" && ok && count2 > 0
                ? QString("Instance (%1, %2)").arg(index / count2 + 1).arg(index % count2 + 1)
                : QString("Instance %1").arg(index + 1);
        auto *item = new QListWidgetItem(label, editSkip);
        item->setData(Qt::UserRole, index);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(patternSkip.contains(index) ? Qt::Unchecked : Qt::Checked);
    }
    syncing = previous;
}

// A click on a previewed pattern instance skips it and previews again, as in SOLIDWORKS.
bool SketchPanel::togglePreviewedInstance(const QString &id) {
    auto mode = lineEditMode->currentText();
    if (editOperation != "Pattern" || lineEditCandidate.empty() || id.isEmpty() ||
        !(mode == "Linear pattern" || mode == "Circular pattern"))
        return false;
    for (auto &s : sketch::parse(lineEditCandidate)) {
        if (s.id != current().id || s.edits.empty())
            continue;
        QCborMap record = s.edits.last().toMap();
        for (auto value : s.edits)
            if (!patternRecord.isEmpty() && value.toMap().value("id").toString() == patternRecord)
                record = value.toMap();
        for (auto instance : record.value("definition").toMap().value("instances").toArray()) {
            auto members = instance.toMap().value("members").toArray();
            if (!members.contains(QCborValue(id)))
                continue;
            patternSkip.insert(int(instance.toMap().value("index").toInteger()));
            refreshSkipList();
            context->setText("Instance skipped · previewing the pattern again");
            guard([&] { requestLineEdit(); });
            return true;
        }
    }
    return false;
}

// The stored pattern whose seed or instance `entity` is; the latest wins.
QString SketchPanel::patternRecordFor(const QString &entity) const {
    if (entity.isEmpty() || (editing ? draft : accepted).empty())
        return {};
    auto &all = editing ? draft : accepted;
    auto &sketch = all[std::clamp(sketches->currentIndex(), 0, int(all.size() - 1))];
    QString found;
    for (auto value : sketch.edits) {
        auto record = value.toMap();
        auto definition = record.value("definition").toMap();
        if (definition.isEmpty())
            continue;
        if (definition.value("entities").toArray().contains(QCborValue(entity)) ||
            record.value("descendants").toArray().contains(QCborValue(entity)))
            found = record.value("id").toString();
    }
    return found;
}

bool SketchPanel::patternEditAvailable() const {
    if (!editing || is3D || draft.empty())
        return false;
    auto ids = relationSelectionOrder;
    if (ids.isEmpty() && !selectedId.isEmpty())
        ids.append(selectedId);
    return ids.size() == 1 && !patternRecordFor(ids.front()).isEmpty();
}

void SketchPanel::beginEditPattern() {
    guard([&] {
        domain::check(patternEditAvailable(), "InvalidInput",
                      "Select one seed or instance of a sketch pattern");
        auto ids = relationSelectionOrder;
        if (ids.isEmpty())
            ids.append(selectedId);
        auto recordId = patternRecordFor(ids.front());
        QCborMap record;
        for (auto value : current().edits)
            if (value.toMap().value("id").toString() == recordId)
                record = value.toMap();
        auto mode = record.value("mode").toString();
        beginEditOperation("Pattern", mode);
        auto definition = record.value("definition").toMap();
        auto parameters = definition.value("parameters").toMap();
        auto units = property("units").toString();
        double unit = domain::toSI(1, "length", units), degree = domain::toSI(1, "angle", "deg");
        bool previous = syncing;
        syncing = true;
        patternRecord = recordId;
        patternSkip.clear();
        editChecks["display_count"]->setChecked(false);
        for (auto index : definition.value("skip").toArray())
            patternSkip.insert(int(index.toInteger()));
        for (auto key : parameters.keys()) {
            auto name = key.toString();
            auto value = parameters.value(key);
            if (name == "equal_spacing" || name == "display_count") {
                editChecks[name]->setChecked(value.toBool());
                continue;
            }
            double number = value.toDouble();
            if (lengthKeys.contains(name))
                number /= unit;
            else if (angleKeys.contains(name))
                number /= degree;
            // A circular pattern's total angle has its own field.
            auto field = mode == "Circular pattern" && name == "angle" ? QString("sweep") : name;
            if (auto *edit = editNumbers.value(field))
                edit->setText(preciseNumber(number));
        }
        lineEditMode->setEnabled(false);
        syncing = previous;
        layoutSketchEdit();
        context->setText("Edit Sketch Pattern · change the parameters or skipped instances, then "
                         "Preview");
    });
}
} // namespace cad
