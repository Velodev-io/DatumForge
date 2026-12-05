// SolidWorks-parity SP-B: accepted sketches stay visible in the 3D graphics area.
// Sketches absorbed by a feature are hidden, as in the SolidWorks FeatureManager.
#include "MainWindow.hpp"
#include "model/History.hpp"
#include "render/Viewport.hpp"
#include "sketch/Curves.hpp"
#include <QTreeWidgetItemIterator>
#include <cmath>
namespace cad {
namespace {
// Sketch rows with whether a feature absorbed them (nested under it in the tree).
void collectSketchRows(const std::vector<model::HistoryItem> &items, QMap<QString, bool> &rows,
                       bool absorbed = false) {
    for (auto &item : items) {
        if (item.role == "Sketch")
            rows.insert(item.id, absorbed);
        collectSketchRows(item.children, rows, true);
    }
}
// Display-only tessellation in world millimetres; exact curves stay with the worker.
void appendSketch(const sketch::Sketch &s, QVector<QVector3D> &segments, QStringList &owners) {
    auto world = [&](sketch::Vec2 p) {
        auto w = s.frame.world(p);
        return QVector3D(float(w[0]), float(w[1]), float(w[2])) * 1000.f;
    };
    auto polyline = [&](const std::vector<sketch::Vec2> &points) {
        for (size_t i = 1; i < points.size(); ++i) {
            segments.append(world(points[i - 1]));
            segments.append(world(points[i]));
            owners.append(s.id);
        }
    };
    for (auto &e : s.entities) {
        if (e.construction || e.kind == "Point")
            continue;
        std::vector<sketch::Vec2> points;
        if (e.kind == "Line") {
            points = {s.entity(e.a).point, s.entity(e.b).point};
        } else if (e.kind == "Circle" || e.kind == "Arc") {
            auto c = s.entity(e.a).point;
            double start = e.kind == "Circle" ? 0 : e.start,
                   sweep = e.kind == "Circle" ? 2 * 3.141592653589793 : e.sweep;
            for (int i = 0; i <= 64; ++i) {
                double t = start + sweep * i / 64;
                points.push_back({c.x + e.radius * std::cos(t), c.y + e.radius * std::sin(t)});
            }
        } else if (sketch::advancedCurve(e.kind)) {
            auto [first, last] = sketch::curveRange(e);
            for (int i = 0; i <= 64; ++i)
                points.push_back(sketch::curveValue(s, e, first + (last - first) * i / 64));
        }
        polyline(points);
    }
}
} // namespace
void MainWindow::syncViewportSketches(const QCborMap &active, bool show) {
    QVector<QVector3D> segments;
    QStringList owners;
    if (show && active.value("type").toString() == "Part") {
        try {
            QMap<QString, bool> rows;
            collectSketchRows(model::partHistory(active), rows);
            auto records = active.value("sketches").toArray();
            if (records.isEmpty())
                records = active.value("model_supports").toMap().value("sketches").toArray();
            auto document = active.value("id").toString();
            for (auto &s : sketch::parse(records))
                if (rows.contains(s.id) && sketchShown(document, s.id, rows.value(s.id)))
                    appendSketch(s, segments, owners);
        } catch (const std::exception &) {
            segments.clear(); // Malformed drafts are reported by the sketch editor instead.
            owners.clear();
        }
    }
    viewport->setSketchSegments(std::move(segments), std::move(owners));
}
void MainWindow::setSketchShown(const QString &sketch, bool absorbed, bool shown) {
    auto &choices = sketchVisibility[state().activeDocument];
    choices.remove(sketchVisibilityKey(sketch, !absorbed));
    choices.insert(sketchVisibilityKey(sketch, absorbed), shown);
    refresh();
}
QTreeWidgetItem *MainWindow::sketchTreeItem(const QString &sketch) const {
    // FeatureManager rows carry the sketch id in Qt::UserRole + 3 (see FeatureTree.cpp).
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole + 3).toString() == sketch &&
            (*it)->data(0, Qt::UserRole + 1).toString() == state().activeDocument)
            return *it;
    return nullptr;
}
} // namespace cad
