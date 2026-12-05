// SolidWorks-parity SP-C: FeatureManager design tree for Part documents.
#include "FeaturePanel.hpp"
#include "HistoryPanel.hpp"
#include "MainWindow.hpp"
#include "SketchPanel.hpp"
#include "domain/Documents.hpp"
#include "evaluation/Plan.hpp"
#include "features/IntentEdits.hpp"
#include "features/ModelingIntent.hpp"
#include "model/History.hpp"
#include "model/Relations.hpp"
#include "model/Rollback.hpp"
#include "model/SupportEditing.hpp"
#include "model/SupportSuppression.hpp"
#include "protocol/Client.hpp"
#include <QAbstractItemDelegate>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <functional>
#include <memory>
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
class EventHook : public QObject {
    std::function<bool(QEvent *)> hook;

  public:
    EventHook(QObject *parent, std::function<bool(QEvent *)> f)
        : QObject(parent), hook(std::move(f)) {}
    bool eventFilter(QObject *, QEvent *event) override {
        return hook(event);
    }
};
// The FeatureManager node id of a row, as model::partHistory and model::parentChild use.
QString nodeId(QTreeWidgetItem *item) {
    auto role = item->data(0, HistoryRole).toString();
    if (role == "Sketch" || role == "SpatialSketch")
        return item->data(0, SketchRole).toString();
    if (role == "PrincipalPlane" || role == "DatumPlane" || role == "DatumAxis")
        return item->data(0, ObjectRole).toString();
    return item->data(0, FeatureRole).toString();
}
// History rows the rollback bar can sit above (SP-K, SP-R).
bool rollbackRow(QTreeWidgetItem *item) {
    return QStringList{"Feature",      "Intent",     "Sketch",   "SpatialSketch",
                       "DerivedCurve", "DatumPlane", "DatumAxis"}
        .contains(item->data(0, HistoryRole).toString());
}
} // namespace
void MainWindow::buildFeatureTree() {
    tree->setHeaderHidden(true);
    tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::showFeatureTreeMenu);
    // Rename edits the name in place (SolidWorks F2). Rows are never edited otherwise.
    tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree->installEventFilter(new EventHook(this, [this](QEvent *event) {
        auto *key = event->type() == QEvent::KeyPress ? static_cast<QKeyEvent *>(event) : nullptr;
        if (!key || key->key() != Qt::Key_F2 || key->modifiers() != Qt::NoModifier)
            return false;
        renameTreeItem(tree->currentItem());
        return true;
    }));
    connect(tree->itemDelegate(), &QAbstractItemDelegate::commitData, this,
            [this](QWidget *editor) {
                auto *line = qobject_cast<QLineEdit *>(editor);
                if (!line || !renaming)
                    return;
                // The tree may be rebuilt afterwards, so leave the editor's signal first.
                QTimer::singleShot(0, this, [this, change = *renaming, text = line->text()] {
                    commitTreeRename(change, text);
                });
            });
    connect(tree->itemDelegate(), &QAbstractItemDelegate::closeEditor, this, [this] {
        if (!renaming)
            return;
        // Show the stored name again. An accepted rename arrives with the next state and
        // rebuilds the tree; a refused one keeps its notice (a refresh would clear it).
        QTimer::singleShot(0, this, [this, change = *std::exchange(renaming, std::nullopt)] {
            for (QTreeWidgetItemIterator it(tree); *it; ++it)
                if ((*it)->data(0, KeyRole).toString() == change.key) {
                    (*it)->setFlags((*it)->flags() & ~Qt::ItemIsEditable);
                    (*it)->setText(0, change.previous);
                }
        });
    });
    // Dragging the rollback bar drops it between the rows under the pointer (SolidWorks).
    auto dragging = std::make_shared<bool>(false);
    rollbackDrag = new EventHook(this, [this, dragging](QEvent *event) {
        auto *mouse = dynamic_cast<QMouseEvent *>(event);
        if (!mouse || mouse->button() == Qt::RightButton)
            return false;
        auto *at = tree->itemAt(mouse->position().toPoint());
        if (event->type() == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton && at &&
            at->data(0, HistoryRole).toString() == "RollbackBar") {
            *dragging = true;
            tree->viewport()->setCursor(Qt::SizeVerCursor);
            return true;
        }
        if (!*dragging)
            return false;
        if (event->type() == QEvent::MouseMove)
            return true;
        if (event->type() != QEvent::MouseButtonRelease)
            return false;
        *dragging = false;
        tree->viewport()->unsetCursor();
        auto *bar = rollbackBarItem();
        if (!bar || at == bar || !client->ready() || client->outstanding())
            return true;
        // The top-level FeatureManager row under the pointer, and which side of it.
        while (at && at->parent() && at->parent() != bar->parent())
            at = at->parent();
        auto *part = bar->parent();
        int index = part->childCount();
        if (at && at->parent() == part) {
            index = part->indexOfChild(at);
            if (mouse->position().y() > tree->visualItemRect(at).center().y())
                ++index;
        }
        QString first;
        for (int i = index; i < part->childCount() && first.isEmpty(); ++i)
            if (rollbackRow(part->child(i)))
                first = nodeId(part->child(i));
        rollTo(first,
               first.isEmpty() ? QString("Roll to end") : "Roll back to " + featureTreeName(first));
        return true;
    });
    tree->viewport()->installEventFilter(rollbackDrag);
}
namespace {
QCborMap activeRecord(const WorkspaceState &state) {
    for (auto v : state.documentRecords)
        if (v.toMap().value("id").toString() == state.activeDocument)
            return v.toMap();
    return {};
}
QStringList sketchIds(const model::SupportDefinition &model) {
    QStringList out;
    for (auto v : model.sketches)
        out.append(v.toMap().value("id").toString());
    return out;
}
// Sketches a history plan needs: the document's own and those its features profile from
// other documents (as HistoryPanel::profiles).
QCborArray historySketches(const WorkspaceState &state, const QCborMap &document) {
    QSet<QString> wanted;
    for (auto &f : features::parse(document.value("features").toArray()))
        wanted.insert(f.parameters.value("sketch").toString());
    QCborArray out;
    for (auto value : state.documentRecords) {
        auto d = value.toMap();
        for (auto s : d.value("sketches").toArray())
            if (d.value("id") == document.value("id") ||
                wanted.contains(s.toMap().value("id").toString()))
                out.append(s);
    }
    return out;
}
} // namespace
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
            if (item.rolledBack) {
                node->setForeground(0, palette().brush(QPalette::Disabled, QPalette::Text));
                node->setToolTip(0, node->toolTip(0) + " (rolled back)");
            }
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
    auto history = model::partHistory(d);
    for (auto &item : history)
        place(row, item);
    // SolidWorks rollback bar: above the first rolled-back row, otherwise at the end. A part
    // kept as a legacy history (history features, no model supports) has none.
    bool rollable =
        !d.value("modeling").toMap().value("intents").toArray().empty() ||
        ((d.contains(QStringLiteral("model_supports")) || d.value("features").toArray().empty()) &&
         std::any_of(history.begin(), history.end(),
                     [](const model::HistoryItem &item) { return item.role != "Feature"; }));
    if (rollable) {
        int at = row->childCount();
        for (int i = 0; i < row->childCount(); ++i)
            if (row->child(i)->toolTip(0).contains("(rolled back)")) {
                at = i;
                break;
            }
        auto *bar = new QTreeWidgetItem;
        row->insertChild(at, bar);
        bar->setData(0, DocumentRole, documentId);
        bar->setData(0, KeyRole, documentId + "/rollback");
        bar->setData(0, HistoryRole, "RollbackBar");
        bar->setData(0, Qt::AccessibleTextRole, "Rollback bar");
        bar->setToolTip(0, "Rollback bar: drag it up or down, or right-click to roll back "
                           "or forward");
        bar->setFlags(Qt::ItemIsEnabled);
        bar->setSizeHint(0, QSize(0, 10));
        auto *line = new QFrame;
        line->setObjectName("rollbackBar");
        line->setToolTip(bar->toolTip(0));
        line->setAttribute(Qt::WA_TransparentForMouseEvents);
        line->setStyleSheet("QFrame#rollbackBar { background: transparent; border: none; "
                            "border-top: 3px solid #2f6fd0; margin: 3px 4px 0 4px; }");
        tree->setItemWidget(bar, 0, line);
    }
    // A new sketch draft has no stored record yet; show it at the end like SolidWorks.
    if (!editing.isEmpty() && !editingShown && documentId == state().activeDocument) {
        auto *node = add(row, sketchPanel->sketchName() + " (editing)", editing);
        node->setIcon(0, commands.get("sketch")->icon());
        node->setData(0, HistoryRole, "Sketch");
    }
}
void MainWindow::editTreeItem(QTreeWidgetItem *item) {
    if (!item || item->data(0, DocumentRole).toString() != state().activeDocument)
        return;
    if (client->outstanding()) {
        // Selecting the row may have started background work; open the editor once it
        // settles rather than ignoring the command.
        deferredEdit = item->data(0, KeyRole).toString();
        return;
    }
    deferredEdit.clear();
    auto role = item->data(0, HistoryRole).toString();
    if (role != "Feature" && item->toolTip(0).contains("(rolled back)")) {
        notice->setText("Roll forward past " + item->text(0) + " before editing it.");
        return;
    }
    if (role != "Feature" && item->toolTip(0).endsWith("(suppressed)")) {
        // Accepting the editor would rebuild it as active; unsuppress first (SolidWorks).
        notice->setText("Unsuppress " + item->text(0) + " before editing it.");
        return;
    }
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
    // The in-place editor opens once the menu has closed and given focus back.
    auto renameLater = [this](QTreeWidgetItem *row) {
        QTimer::singleShot(0, this, [this, key = row->data(0, KeyRole).toString()] {
            for (QTreeWidgetItemIterator it(tree); *it; ++it)
                if ((*it)->data(0, KeyRole).toString() == key) {
                    renameTreeItem(*it);
                    return;
                }
        });
    };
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
    bool suppressedRow = item->toolTip(0).endsWith("(suppressed)");
    bool rolledBackRow = item->toolTip(0).contains("(rolled back)");
    // A suppressed or rolled-back item is unsuppressed or rolled forward before its
    // definition is edited (SolidWorks).
    if (role == "Sketch" || role == "SpatialSketch")
        entry("Edit Sketch", idle && !busy && !suppressedRow && !rolledBackRow,
              [this, item] { editTreeItem(item); });
    if (role == "Sketch" && !item->data(0, SketchRole).toString().isEmpty())
        entry("Rename", idle && !busy, [renameLater, item] {
            renameLater(item);
        })->setShortcut(QKeySequence(Qt::Key_F2));
    if (role == "Feature" || role == "Intent" || role == "DerivedCurve") {
        entry("Edit Feature",
              idle && !busy && !(role != "Feature" && (suppressedRow || rolledBackRow)),
              [this, item] { editTreeItem(item); });
        // A profile sketch is reachable from its consuming feature, as in SolidWorks.
        for (int i = 0; i < item->childCount(); ++i)
            if (item->child(i)->data(0, HistoryRole).toString() == "Sketch") {
                auto *child = item->child(i);
                entry("Edit Sketch",
                      idle && !busy && !child->toolTip(0).endsWith("(suppressed)") &&
                          !child->toolTip(0).contains("(rolled back)"),
                      [this, child] { editTreeItem(child); });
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
        // History features behave like modeling features (SP-J): Suppress/Unsuppress act at
        // once and take dependents and parents along, and Delete asks first. Rename uses the
        // history panel.
        menu.addSeparator();
        auto feature = item->data(0, FeatureRole).toString();
        auto name = item->text(0);
        bool enabled = commands.get("history")->isEnabled() && !busy;
        if (!suppressedRow)
            entry("Suppress", enabled, [this, feature, name] {
                changeIntent({feature, "Suppress", name, false, false, true});
            });
        else {
            entry("Unsuppress", enabled, [this, feature, name] {
                changeIntent({feature, "Unsuppress", name, false, false, true});
            });
            entry("Unsuppress with Dependents", enabled, [this, feature, name] {
                changeIntent({feature, "UnsuppressDependents", name, false, false, true});
            });
        }
        entry("Delete...", enabled,
              [this, feature, name] { confirmDeleteHistoryFeature(feature, name); });
        entry("Rename...", enabled, [this, feature] {
            historyPanel->begin(activeRecord(state()), feature);
            historyPanel->chooseAction("Rename");
        });
    }
    if (role == "Intent") {
        // SolidWorks Suppress/Unsuppress act at once and take parents/children along; Delete
        // asks first. The worker rebuilds and refuses the change if a feature would fail.
        menu.addSeparator();
        auto feature = item->data(0, FeatureRole).toString();
        auto name = item->text(0);
        // The worker validates against the accepted revision, so a stale display after a
        // refused change does not block the next one.
        bool enabled = idle && !busy;
        if (!suppressedRow)
            entry("Suppress", enabled,
                  [this, feature, name] { changeIntent({feature, "Suppress", name}); });
        else {
            entry("Unsuppress", enabled,
                  [this, feature, name] { changeIntent({feature, "Unsuppress", name}); });
            entry("Unsuppress with Dependents", enabled,
                  [this, feature, name] { changeIntent({feature, "UnsuppressDependents", name}); });
        }
        entry("Delete...", enabled, [this, feature, name] { confirmDeleteIntent(feature, name); });
        entry("Rename", enabled, [renameLater, item] {
            renameLater(item);
        })->setShortcut(QKeySequence(Qt::Key_F2));
        menu.addSeparator();
        entry("Rollback", enabled,
              [this, feature, name] { rollTo(feature, "Roll back to " + name); });
    }
    if (QStringList{"Sketch", "SpatialSketch", "DerivedCurve", "DatumPlane", "DatumAxis"}.contains(
            role) &&
        !item->text(0).endsWith(" (editing)")) {
        // SolidWorks Suppress for sketches, curves and reference geometry (SP-Q): features
        // using a sketch and sketches on a plane are suppressed with it. A part still kept as
        // a legacy history (no model supports) suppresses its features in the history panel.
        auto id = role == "DerivedCurve"     ? item->data(0, FeatureRole).toString()
                  : role.startsWith("Datum") ? item->data(0, ObjectRole).toString()
                                             : item->data(0, SketchRole).toString();
        auto active = activeRecord(state());
        bool enabled = idle && !busy && !id.isEmpty() &&
                       (active.contains(QStringLiteral("model_supports")) ||
                        active.value("features").toArray().isEmpty());
        auto name = item->text(0);
        menu.addSeparator();
        if (!suppressedRow)
            entry("Suppress", enabled, [this, id, name] { changeIntent({id, "Suppress", name}); });
        else {
            entry("Unsuppress", enabled,
                  [this, id, name] { changeIntent({id, "Unsuppress", name}); });
            entry("Unsuppress with Dependents", enabled,
                  [this, id, name] { changeIntent({id, "UnsuppressDependents", name}); });
        }
        // SP-R: the bar goes above any top-level row, not only features.
        if (item->parent() && !item->parent()->parent()) {
            menu.addSeparator();
            entry("Rollback", enabled, [this, id, name] { rollTo(id, "Roll back to " + name); });
        }
    }
    if (role == "RollbackBar") {
        auto active = activeRecord(state());
        auto first = model::rollbackPosition(active);
        auto rows = model::rollbackRows(active);
        QString next;
        if (auto at = rows.indexOf(first); at >= 0 && at + 1 < rows.size())
            next = rows[at + 1];
        bool enabled = idle && !busy;
        entry("Roll Forward", enabled && !first.isEmpty(),
              [this, next] { rollTo(next, "Roll forward"); });
        auto document = state().activeDocument;
        entry("Roll to Previous",
              enabled && previousRollback.contains(document) &&
                  previousRollback.value(document) != first,
              [this, document] { rollTo(previousRollback.value(document), "Roll to previous"); });
        entry("Roll to End", enabled && !first.isEmpty(), [this] { rollTo({}, "Roll to end"); });
    }
    if (QStringList{"Intent", "Feature", "Sketch", "SpatialSketch", "DerivedCurve", "DatumPlane",
                    "DatumAxis", "PrincipalPlane"}
            .contains(role) &&
        !item->text(0).endsWith(" (editing)")) {
        menu.addSeparator();
        entry("Parent/Child...", true, [this, item] { showParentChild(item); });
    }
    if (menu.isEmpty())
        return;
    menu.exec(tree->viewport()->mapToGlobal(position));
}
void MainWindow::renameTreeItem(QTreeWidgetItem *item) {
    // Selecting the row may start background work; the new name waits for it to settle.
    if (!item || item->data(0, DocumentRole).toString() != state().activeDocument ||
        !client->ready() || sketchPanel->active() || featurePanel->active() ||
        historyPanel->active())
        return;
    auto role = item->data(0, HistoryRole).toString();
    if (role == "Feature") {
        if (!commands.get("history")->isEnabled() || client->outstanding())
            return;
        historyPanel->begin(activeRecord(state()), item->data(0, FeatureRole).toString());
        historyPanel->chooseAction("Rename");
        return;
    }
    auto id = role == "Intent"   ? item->data(0, FeatureRole).toString()
              : role == "Sketch" ? item->data(0, SketchRole).toString()
                                 : QString();
    if (id.isEmpty())
        return;
    renaming = TreeRename{role, id, item->text(0), item->data(0, KeyRole).toString()};
    tree->setCurrentItem(item);
    item->setFlags(item->flags() | Qt::ItemIsEditable);
    tree->editItem(item, 0);
}
void MainWindow::commitTreeRename(const TreeRename &rename, const QString &text) {
    auto name = text.trimmed();
    if (name == rename.previous)
        return;
    auto active = activeRecord(state());
    // SolidWorks refuses an empty name and one already used in the FeatureManager.
    if (name.isEmpty()) {
        notice->setText("Enter a name for " + rename.previous + ".");
        return;
    }
    auto names = model::featureNames(active);
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        if (it.key() != rename.id && it.value().compare(name, Qt::CaseInsensitive) == 0) {
            notice->setText("The name " + name + " is already in use.");
            return;
        }
    if (!client->ready())
        return;
    if (client->outstanding()) {
        deferredRename = {rename, name};
        return;
    }
    deferredRename.reset();
    try {
        auto model = model::editableSupports(active);
        auto payload = sketch::fields({{"model", QCborMap{}}});
        if (rename.role == "Intent") {
            auto intents = active.value("modeling").toMap().value("intents").toArray();
            payload.insert(QStringLiteral("intents"),
                           model::keepFeatureNames(active, intents, {{rename.id, name}}));
        } else {
            QCborArray sketches;
            for (auto value : model.sketches) {
                auto sketch = value.toMap();
                if (sketch.value("id").toString() == rename.id)
                    sketch.insert(QStringLiteral("name"), domain::label(name));
                sketches.append(sketch);
            }
            model.sketches = sketches;
        }
        payload.insert(QStringLiteral("model"), model.map());
        pendingIntentChange = "Rename " + rename.previous;
        client->projectCommand("SetModelSupports", payload);
    } catch (const std::exception &e) {
        notice->setText(QString::fromUtf8(e.what()));
    }
}
void MainWindow::showParentChild(QTreeWidgetItem *item) {
    auto id = nodeId(item);
    if (id.isEmpty())
        return;
    auto active = activeRecord(state());
    auto relations = model::parentChild(active, id);
    auto names = model::featureNames(active);
    QHash<QString, QTreeWidgetItem *> rows;
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->data(0, DocumentRole).toString() == state().activeDocument &&
            !nodeId(*it).isEmpty())
            rows.insert(nodeId(*it), *it);
    QDialog dialog(this);
    dialog.setObjectName("parentChildDialog");
    dialog.setWindowTitle("Parent/Child Relationships");
    auto *layout = new QVBoxLayout(&dialog);
    auto *selected = new QLabel("Selected item: " + item->text(0), &dialog);
    selected->setObjectName("parentChildSelected");
    layout->addWidget(selected);
    auto *list = new QTreeWidget(&dialog);
    list->setObjectName("parentChildTree");
    list->setHeaderHidden(true);
    for (auto [title, ids] : {std::pair{QString("Parents"), relations.parents},
                              std::pair{QString("Children"), relations.children}}) {
        auto *group = new QTreeWidgetItem(list, {title});
        for (auto &node : ids) {
            auto *row = rows.value(node);
            auto *entry = new QTreeWidgetItem({row ? row->text(0) : names.value(node, node)});
            if (row)
                entry->setIcon(0, row->icon(0));
            group->addChild(entry); // The group owns its rows.
        }
        if (ids.empty())
            group->addChild(new QTreeWidgetItem({"None"}));
        group->setExpanded(true);
    }
    layout->addWidget(list);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(360, 320);
    dialog.exec();
}
QString MainWindow::featureTreeName(const QString &feature) const {
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if (rollbackRow(*it) && nodeId(*it) == feature)
            return (*it)->text(0);
    return feature;
}
// SolidWorks Confirm Delete: the item, its dependent features and absorbed sketches, with
// "Delete child features" and "Delete absorbed features".
void MainWindow::confirmDeleteIntent(const QString &id, const QString &name) {
    auto active = activeRecord(state());
    auto modeling = active.value("modeling").toMap();
    auto intents = modeling.value("intents").toArray();
    auto provenance = modeling.value("provenance").toArray();
    QStringList children, absorbed;
    try {
        auto edit = features::deleteIntents(intents, provenance, {id}, true);
        for (auto &child : edit.added)
            children.append(featureTreeName(child));
        for (auto &sketch : features::absorbedSketches(
                 intents, edit.intents, sketchIds(model::editableSupports(active)))) {
            auto *row = sketchTreeItem(sketch);
            absorbed.append(row ? row->text(0) : sketch);
        }
        absorbed.sort();
    } catch (const std::exception &e) {
        notice->setText(QString::fromUtf8(e.what()));
        return;
    }
    QDialog confirm(this);
    confirm.setObjectName("confirmDeleteFeature");
    confirm.setWindowTitle("Confirm Delete");
    auto *layout = new QVBoxLayout(&confirm);
    auto *items = new QLabel(&confirm);
    items->setObjectName("deleteItems");
    QString text = "Delete " + name + "?";
    if (!children.isEmpty())
        text += "\n\nDependent features: " + children.join(", ");
    if (!absorbed.isEmpty())
        text += "\nAbsorbed features: " + absorbed.join(", ");
    items->setText(text);
    layout->addWidget(items);
    auto *deleteChildren = new QCheckBox("Delete child features", &confirm);
    deleteChildren->setObjectName("deleteChildFeatures");
    deleteChildren->setEnabled(!children.isEmpty());
    // The worker refuses a part with failing features, so children go with their parent
    // unless the user clears this (and the delete is then refused with an explanation).
    deleteChildren->setChecked(!children.isEmpty());
    auto *deleteAbsorbed = new QCheckBox("Delete absorbed features", &confirm);
    deleteAbsorbed->setObjectName("deleteAbsorbedFeatures");
    deleteAbsorbed->setEnabled(!absorbed.isEmpty());
    layout->addWidget(deleteChildren);
    layout->addWidget(deleteAbsorbed);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Yes | QDialogButtonBox::No, &confirm);
    buttons->button(QDialogButtonBox::Yes)->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, &confirm, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &confirm, &QDialog::reject);
    layout->addWidget(buttons);
    if (confirm.exec() == QDialog::Accepted)
        changeIntent(
            {id, "Delete", name, deleteChildren->isChecked(), deleteAbsorbed->isChecked()});
}
void MainWindow::changeHistoryFeature(const IntentChange &change) {
    auto active = activeRecord(state());
    auto before = active.value("features").toArray();
    auto sketches = historySketches(state(), active);
    try {
        QCborArray after;
        if (change.action == "Delete")
            after = evaluation::change(sketches, before, "Delete", change.id,
                                       sketch::fields({{"cascade", change.children}}));
        else
            after = evaluation::suppressFeatures(sketches, before, change.id,
                                                 change.action == "Suppress",
                                                 change.action == "UnsuppressDependents");
        if (after == before)
            return;
        pendingIntentChange =
            (change.action == "UnsuppressDependents" ? QString("Unsuppress") : change.action) +
            " " + change.name;
        client->projectCommand("CommitHistory", sketch::fields({{"features", after}}));
    } catch (const std::exception &e) {
        // Delete without its dependents is refused before anything is sent.
        auto *box = new QMessageBox(QMessageBox::Warning, "Rebuild error",
                                    "Cannot " + change.action.toLower() + " " + change.name + ": " +
                                        QString::fromUtf8(e.what()) +
                                        "\n\nThe part is unchanged. Delete it with Delete "
                                        "child features, or delete the dependent features first.",
                                    QMessageBox::Ok, this);
        box->setObjectName("intentChangeFailed");
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setModal(false);
        box->show();
    }
}
void MainWindow::confirmDeleteHistoryFeature(const QString &id, const QString &name) {
    auto active = activeRecord(state());
    QStringList children;
    try {
        evaluation::Plan plan(historySketches(state(), active), active.value("features").toArray());
        for (auto &child : plan.descendants.value(id))
            children.append(featureTreeName(child));
    } catch (const std::exception &e) {
        notice->setText(QString::fromUtf8(e.what()));
        return;
    }
    QDialog confirm(this);
    confirm.setObjectName("confirmDeleteFeature");
    confirm.setWindowTitle("Confirm Delete");
    auto *layout = new QVBoxLayout(&confirm);
    auto *items = new QLabel(&confirm);
    items->setObjectName("deleteItems");
    items->setText(
        "Delete " + name + "?" +
        (children.isEmpty() ? QString() : "\n\nDependent features: " + children.join(", ")));
    layout->addWidget(items);
    auto *deleteChildren = new QCheckBox("Delete child features", &confirm);
    deleteChildren->setObjectName("deleteChildFeatures");
    deleteChildren->setEnabled(!children.isEmpty());
    deleteChildren->setChecked(!children.isEmpty());
    layout->addWidget(deleteChildren);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Yes | QDialogButtonBox::No, &confirm);
    buttons->button(QDialogButtonBox::Yes)->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, &confirm, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &confirm, &QDialog::reject);
    layout->addWidget(buttons);
    if (confirm.exec() == QDialog::Accepted)
        changeIntent({id, "Delete", name, deleteChildren->isChecked(), false, true});
}
QTreeWidgetItem *MainWindow::rollbackBarItem() const {
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->data(0, HistoryRole).toString() == "RollbackBar" &&
            (*it)->data(0, DocumentRole).toString() == state().activeDocument)
            return *it;
    return nullptr;
}
void MainWindow::rollTo(const QString &first, const QString &description) {
    changeIntent({first, "Rollback", description});
}
void MainWindow::changeIntent(const IntentChange &change) {
    if (!client->ready())
        return;
    if (client->outstanding()) {
        // Selecting the row may have started background work; apply once it settles.
        deferredIntentChange = change;
        return;
    }
    deferredIntentChange.reset();
    if (change.history) {
        changeHistoryFeature(change);
        return;
    }
    auto active = activeRecord(state());
    auto modeling = active.value("modeling").toMap();
    auto intents = modeling.value("intents").toArray();
    auto provenance = modeling.value("provenance").toArray();
    if (change.action == "Rollback") {
        // The bar moves without rebuilding the rolled-back rows (SolidWorks rollback). Rows
        // below it are features, sketches, curves and datums alike (SP-R).
        auto current = model::rollbackPosition(active);
        if (current == change.id)
            return;
        try {
            auto rolled = model::rollPart(active, change.id);
            auto payload = sketch::fields({{"model", rolled.supports.map()}});
            if (active.contains(QStringLiteral("modeling")))
                payload.insert(QStringLiteral("intents"), rolled.intents);
            previousRollback.insert(state().activeDocument, current);
            pendingIntentChange = change.name;
            client->projectCommand("SetModelSupports", payload);
        } catch (const std::exception &e) {
            notice->setText(QString::fromUtf8(e.what()));
        }
        return;
    }
    if (change.action != "Delete") {
        // Suppress/Unsuppress for features, sketches, curves and datums, with their parents
        // and children across both (SP-Q).
        try {
            auto edit = change.action == "Suppress"
                            ? model::suppressPart(active, {change.id})
                            : model::unsuppressPart(active, {change.id},
                                                    change.action == "UnsuppressDependents");
            auto payload = sketch::fields({{"model", edit.supports.map()}});
            if (active.contains(QStringLiteral("modeling")))
                payload.insert(QStringLiteral("intents"), edit.intents);
            pendingIntentChange =
                (change.action == "UnsuppressDependents" ? QString("Unsuppress") : change.action) +
                " " + change.name;
            client->projectCommand("SetModelSupports", payload);
        } catch (const std::exception &e) {
            notice->setText(QString::fromUtf8(e.what()));
        }
        return;
    }
    if (std::none_of(intents.begin(), intents.end(),
                     [&](auto v) { return v.toMap().value("id").toString() == change.id; }))
        return;
    try {
        auto edit = features::deleteIntents(intents, provenance, {change.id}, change.children);
        auto model = model::editableSupports(active);
        if (change.absorbed) {
            auto sketches = features::absorbedSketches(intents, edit.intents, sketchIds(model));
            QCborArray kept;
            for (auto v : model.sketches)
                if (!sketches.contains(v.toMap().value("id").toString()))
                    kept.append(v);
            model.sketches = kept;
            for (auto &sketch : sketches) {
                model.history.removeAll(sketch);
                model.suppressed.removeAll(sketch);
            }
            std::erase_if(model.attachments, [&](auto &a) { return sketches.contains(a.sketch); });
        }
        // Other features keep their names (SolidWorks does not renumber on delete).
        edit.intents = model::keepFeatureNames(active, edit.intents);
        pendingIntentChange = change.action + " " + change.name;
        client->projectCommand("SetModelSupports",
                               sketch::fields({{"model", model.map()}, {"intents", edit.intents}}));
    } catch (const std::exception &e) {
        notice->setText(QString::fromUtf8(e.what()));
    }
}
void MainWindow::reportIntentChange() {
    if (client->outstanding())
        return;
    if (deferredIntentChange) {
        auto deferred = *std::exchange(deferredIntentChange, std::nullopt);
        changeIntent(deferred);
        return;
    }
    if (deferredRename) {
        auto [rename, name] = *std::exchange(deferredRename, std::nullopt);
        commitTreeRename(rename, name);
        return;
    }
    if (!deferredEdit.isEmpty()) {
        auto key = std::exchange(deferredEdit, QString());
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->data(0, KeyRole).toString() == key) {
                editTreeItem(*it);
                return;
            }
        return;
    }
    if (pendingIntentChange.isEmpty())
        return;
    auto change = std::exchange(pendingIntentChange, QString());
    if (state().phase != Phase::Failed)
        return;
    // SolidWorks "What's Wrong": the part is unchanged because a later feature would fail.
    auto *box = new QMessageBox(
        QMessageBox::Warning, "Rebuild error",
        "Cannot " + change.section(' ', 0, 0).toLower() + " " + change.section(' ', 1) + ": " +
            state().message +
            (change.startsWith("Rename") ? QString("\n\nThe part is unchanged.")
             : change.startsWith("Roll") ? QString("\n\nThe part is unchanged. Edit, suppress "
                                                   "or delete the failing feature first.")
                                         : QString("\n\nThe part is unchanged. Suppress, edit "
                                                   "or delete the features that depend on it "
                                                   "first, or delete it with Delete child "
                                                   "features.")),
        QMessageBox::Ok, this);
    box->setObjectName("intentChangeFailed");
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setModal(false);
    box->show();
    // The accepted part did not change: show it as current again, not "Rebuild required".
    client->displayPart();
}
} // namespace cad
