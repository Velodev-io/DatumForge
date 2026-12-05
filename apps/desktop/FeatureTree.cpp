// SolidWorks-parity SP-C: FeatureManager design tree for Part documents.
#include "FeaturePanel.hpp"
#include "HistoryPanel.hpp"
#include "MainWindow.hpp"
#include "SketchPanel.hpp"
#include "model/History.hpp"
#include "protocol/Client.hpp"
#include <QMenu>
#include <functional>
namespace cad {
namespace {
// Item data roles shared with the selection, datum and editing handlers.
constexpr int DocumentRole = Qt::UserRole + 1, KeyRole = Qt::UserRole + 2,
              SketchRole = Qt::UserRole + 3, PlaneRole = Qt::UserRole + 4,
              FeatureRole = Qt::UserRole + 5, ObjectRole = Qt::UserRole + 6,
              HistoryRole = Qt::UserRole + 8;
QString commandFor(const QString &type, const QString &operation = {}) {
    // Cuts carry their own SolidWorks icon (Cut-Extrude, Cut-Revolve).
    if (operation == "Cut" && (type == "Extrude" || type == "Revolve"))
        return type == "Extrude" ? "extrude.cut" : "revolve.cut";
    static const QMap<QString, QString> ids{{"Extrude", "extrude"},
                                            {"Revolve", "revolve"},
                                            {"Draft", "draft"},
                                            {"Fillet", "fillet"},
                                            {"Chamfer", "chamfer"},
                                            {"Hole", "hole"},
                                            {"Rib", "rib"},
                                            {"LinearPattern", "pattern"},
                                            {"CircularPattern", "circularPattern"},
                                            {"Mirror", "mirror"},
                                            {"CosmeticThread", "thread"},
                                            {"Shell", "shell"},
                                            {"Sweep", "sweep"},
                                            {"Loft", "loft"},
                                            {"Sketch", "sketch"},
                                            {"SpatialSketch", "sketch.3d"},
                                            {"ProjectedCurve", "curve.projected"},
                                            {"SketchOnSketch", "curve.projected"},
                                            {"SketchOnFaces", "curve.projected"},
                                            {"CompositeCurve", "curve.composite"},
                                            {"HelixSpiral", "curve.helix"}};
    return ids.value(type, "extrude");
}
} // namespace
void MainWindow::buildFeatureTree() {
    tree->setHeaderHidden(true);
    tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::showFeatureTreeMenu);
}
void MainWindow::buildPartHistory(QTreeWidgetItem *row, const QCborMap &d,
                                  const QString &selectedKey, const QSet<QString> &expanded) {
    auto documentId = d.value("id").toString();
    auto add = [&](QTreeWidgetItem *parent, const QString &text, const QString &key) {
        auto *node = new QTreeWidgetItem(parent, {text});
        node->setData(0, DocumentRole, documentId);
        node->setData(0, KeyRole, key);
        node->setSelected(selectedKey == key);
        return node;
    };
    auto supports = d.value("model_supports").toMap();
    auto material = supports.value("material").toMap().value("name").toString();
    if (material.isEmpty())
        for (auto value : supports.value("materials").toArray())
            material = value.toMap().value("name").toString();
    auto *materialRow =
        add(row, material.isEmpty() ? QStringLiteral("Material <not specified>") : material,
            documentId + "/material");
    materialRow->setIcon(
        0, commands.get("material.manage") ? commands.get("material.manage")->icon() : QIcon());
    materialRow->setData(0, HistoryRole, "Material");
    // SolidWorks principal planes: Front = XY, Top = XZ, Right = YZ.
    for (auto [plane, label] : {std::pair{"XY", "Front Plane"}, std::pair{"XZ", "Top Plane"},
                                std::pair{"YZ", "Right Plane"}}) {
        auto *node = add(row, label, documentId + "/" + plane);
        node->setData(0, PlaneRole, QString(plane));
        node->setData(0, ObjectRole, "principal/" + QString(plane));
        node->setData(0, HistoryRole, "PrincipalPlane");
        node->setToolTip(0, QString(label) + " (" + plane + ")");
        if (auto *icon = commands.get("datum.browser"))
            node->setIcon(0, icon->icon());
    }
    auto *origin = add(row, "Origin", documentId + "/origin");
    origin->setData(0, HistoryRole, "Origin");
    // Principal axes stay selectable for revolve/pattern inputs, as temporary axes.
    for (auto axis : {"X", "Y", "Z"}) {
        auto *node = add(row, QString(axis) + " Axis", documentId + "/axis/" + axis);
        node->setData(0, ObjectRole, "principal/" + QString(axis));
        node->setData(0, HistoryRole, "PrincipalAxis");
        node->setHidden(true);
    }
    QString editing = sketchPanel && sketchPanel->active() ? sketchPanel->sketchId() : QString();
    bool editingShown = false;
    std::function<QTreeWidgetItem *(QTreeWidgetItem *, const model::HistoryItem &)> place =
        [&](QTreeWidgetItem *parent, const model::HistoryItem &item) {
            bool isEditing = !editing.isEmpty() && item.id == editing;
            editingShown |= isEditing;
            auto *node =
                add(parent, item.name + (isEditing ? QStringLiteral(" (editing)") : QString()),
                    item.id);
            node->setData(0, HistoryRole, item.role);
            node->setToolTip(0, item.type.isEmpty() ? item.role : item.type);
            if (auto *action = commands.get(commandFor(item.type, item.operation)))
                node->setIcon(0, action->icon());
            if (item.suppressed) {
                node->setForeground(0, palette().brush(QPalette::Disabled, QPalette::Text));
                node->setToolTip(0, node->toolTip(0) + " (suppressed)");
            }
            if (item.role == "Sketch") {
                node->setData(0, SketchRole, item.id);
                node->setData(0, ObjectRole, "sketch/" + item.id);
            } else if (item.role == "SpatialSketch") {
                node->setData(0, SketchRole, item.id);
                node->setData(0, ObjectRole, "spatial_sketch/" + item.id);
            } else if (item.role == "DerivedCurve") {
                node->setData(0, FeatureRole, item.id);
                node->setData(0, ObjectRole, "derived_curve/" + item.id);
            } else if (item.role == "DatumPlane" || item.role == "DatumAxis") {
                node->setData(0, ObjectRole, item.id);
                if (auto *icon = commands.get("datum.browser"))
                    node->setIcon(0, icon->icon());
            } else
                node->setData(0, FeatureRole, item.id);
            for (auto &child : item.children)
                place(node, child);
            node->setExpanded(expanded.contains(item.id) ||
                              std::any_of(item.children.begin(), item.children.end(),
                                          [&](auto &c) { return c.id == editing; }));
            return node;
        };
    for (auto &item : model::partHistory(d))
        place(row, item);
    // A new sketch draft has no stored record yet; show it at the end like SolidWorks.
    if (!editing.isEmpty() && !editingShown && documentId == state().activeDocument) {
        auto *node = add(row, sketchPanel->sketchName() + " (editing)", editing);
        node->setIcon(0, commands.get("sketch")->icon());
        node->setData(0, HistoryRole, "Sketch");
    }
}
void MainWindow::editTreeItem(QTreeWidgetItem *item) {
    if (!item || client->outstanding() ||
        item->data(0, DocumentRole).toString() != state().activeDocument)
        return;
    auto role = item->data(0, HistoryRole).toString();
    if (role == "Sketch" && !item->data(0, SketchRole).toString().isEmpty()) {
        if (!sketchPanel->active()) {
            sketchPanel->chooseSketch(item->data(0, SketchRole).toString());
            sketchPanel->editSelected();
        }
    } else if (role == "SpatialSketch") {
        if (!sketchPanel->active())
            sketchPanel->begin3D(item->data(0, SketchRole).toString());
    } else if (!item->data(0, FeatureRole).toString().isEmpty()) {
        if (!featurePanel->active() && !sketchPanel->active())
            featurePanel->begin({}, item->data(0, FeatureRole).toString());
    }
}
void MainWindow::showFeatureTreeMenu(const QPoint &position) {
    auto *item = tree->itemAt(position);
    if (!item || item->data(0, DocumentRole).toString() != state().activeDocument)
        return;
    tree->setCurrentItem(item);
    bool idle = client->ready() && !client->outstanding();
    bool busy = sketchPanel->active() || featurePanel->active() || historyPanel->active();
    auto role = item->data(0, HistoryRole).toString();
    QMenu menu(tree);
    menu.setObjectName("featureTreeMenu");
    auto entry = [&](const QString &text, bool enabled, auto handler) {
        auto *action = menu.addAction(text);
        action->setObjectName("featureTree." + QString(text).remove(' ').remove('.'));
        action->setEnabled(enabled);
        connect(action, &QAction::triggered, this, handler);
        return action;
    };
    if (role == "PrincipalPlane" || role == "DatumPlane") {
        auto plane = item->data(0, PlaneRole).toString();
        if (!plane.isEmpty())
            entry("Sketch", idle && !busy, [this, plane] {
                sketchPanel->choosePlane(plane);
                sketchPanel->begin();
                refresh();
            });
    }
    if (role == "Sketch" || role == "SpatialSketch")
        entry("Edit Sketch", idle && !busy, [this, item] { editTreeItem(item); });
    if (role == "Feature" || role == "Intent" || role == "DerivedCurve") {
        entry("Edit Feature", idle && !busy, [this, item] { editTreeItem(item); });
        // A profile sketch is reachable from its consuming feature, as in SolidWorks.
        for (int i = 0; i < item->childCount(); ++i)
            if (item->child(i)->data(0, HistoryRole).toString() == "Sketch") {
                auto *child = item->child(i);
                entry("Edit Sketch", idle && !busy, [this, child] { editTreeItem(child); });
                break;
            }
    }
    auto object = item->data(0, ObjectRole).toString();
    if (!object.isEmpty() && datumLabels.contains(object)) {
        menu.addSeparator();
        entry("Normal To", commands.get("view.normalTo")->isEnabled(),
              [this] { commands.get("view.normalTo")->trigger(); });
        if (role == "Sketch") {
            // Hide/Show on a sketch toggles its curves in the graphics area, as in SolidWorks.
            auto sketch = item->data(0, SketchRole).toString();
            auto parentRole =
                item->parent() ? item->parent()->data(0, HistoryRole).toString() : QString();
            bool absorbed = !parentRole.isEmpty();
            bool shown = sketchShown(state().activeDocument, sketch, absorbed);
            entry(shown ? "Hide" : "Show", !sketchPanel->active(),
                  [this, sketch, absorbed, shown] { setSketchShown(sketch, absorbed, !shown); });
        } else {
            bool shown = datumVisibility.value(datumScope).value(object, !object.contains('/'));
            entry(shown ? "Hide" : "Show", idle,
                  [this, object, shown] { setDatumVisible(object, !shown); });
        }
    }
    if (role == "Feature") {
        menu.addSeparator();
        auto feature = item->data(0, FeatureRole).toString();
        bool historyEnabled = commands.get("history")->isEnabled();
        for (auto action : {"Suppress", "Rename", "Delete"}) {
            QString text = action;
            if (text == "Suppress" && item->toolTip(0).endsWith("(suppressed)"))
                text = "Unsuppress";
            entry(text + "...", historyEnabled && !busy, [this, feature, action] {
                QCborMap active;
                for (auto v : state().documentRecords)
                    if (v.toMap().value("id").toString() == state().activeDocument)
                        active = v.toMap();
                historyPanel->begin(active, feature);
                historyPanel->chooseAction(action);
            });
        }
    }
    if (menu.isEmpty())
        return;
    menu.exec(tree->viewport()->mapToGlobal(position));
}
} // namespace cad
