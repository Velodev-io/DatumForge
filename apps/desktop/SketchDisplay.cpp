// SolidWorks-parity SP-B: accepted sketches stay visible in the 3D graphics area.
// Sketches absorbed by a feature are hidden, as in the SolidWorks FeatureManager.
#include "MainWindow.hpp"
#include "model/History.hpp"
#include "render/Viewport.hpp"
#include "sketch/Curves.hpp"
#include <QJsonDocument>
#include <QJsonObject>
#include <QTreeWidgetItemIterator>
#include <cmath>
namespace cad {
namespace {
// Sketch rows with whether a feature absorbed them (nested under it in the tree). Suppressed
// and rolled-back sketches are not drawn (SolidWorks).
void collectSketchRows(const std::vector<model::HistoryItem> &items, QMap<QString, bool> &rows,
                       bool absorbed = false) {
    for (auto &item : items) {
        if (item.role == "Sketch" && !item.suppressed && !item.rolledBack)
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
    saveDisplayState();
    refresh();
}
namespace {
QString displayKey(const QString &document) {
    return QStringLiteral("display/") + document;
}
// Sketches are shown unless a feature absorbed them; datum outputs are shown, principal and
// sketch planes hidden.
bool sketchDefault(const QString &key) {
    return !key.endsWith(QStringLiteral("#absorbed"));
}
bool datumDefault(const QString &id) {
    return !id.contains('/');
}
} // namespace
void MainWindow::loadDisplayState() {
    const auto &s = state();
    if (!s.projectOpen)
        return;
    if (displayProject != s.context.project) {
        displayProject = s.context.project;
        displayLoaded.clear();
        sketchVisibility.clear();
        datumVisibility.clear();
    }
    auto document = s.activeDocument;
    if (document.isEmpty() || displayLoaded.contains(document))
        return;
    displayLoaded.insert(document);
    auto saved =
        QJsonDocument::fromJson(settings->value(displayKey(document)).toString().toUtf8()).object();
    auto read = [&](const char *group) {
        QMap<QString, bool> out;
        auto values = saved.value(QLatin1String(group)).toObject();
        for (auto it = values.begin(); it != values.end(); ++it)
            if (it.value().isBool())
                out.insert(it.key(), it.value().toBool());
        return out;
    };
    sketchVisibility[document] = read("sketches");
    datumVisibility[s.context.project + "/" + document] = read("datums");
}
void MainWindow::saveDisplayState() {
    const auto &s = state();
    auto document = s.activeDocument;
    if (!s.projectOpen || document.isEmpty())
        return;
    // Only choices that differ from the default are kept.
    QJsonObject sketches, datums;
    auto sketchChoices = sketchVisibility.value(document);
    for (auto it = sketchChoices.cbegin(); it != sketchChoices.cend(); ++it)
        if (it.value() != sketchDefault(it.key()))
            sketches.insert(it.key(), it.value());
    auto datumChoices = datumVisibility.value(s.context.project + "/" + document);
    for (auto it = datumChoices.cbegin(); it != datumChoices.cend(); ++it)
        if (it.value() != datumDefault(it.key()))
            datums.insert(it.key(), it.value());
    if (sketches.isEmpty() && datums.isEmpty())
        settings->remove(displayKey(document));
    else
        settings->setValue(
            displayKey(document),
            QString::fromUtf8(QJsonDocument(QJsonObject{{"sketches", sketches}, {"datums", datums}})
                                  .toJson(QJsonDocument::Compact)));
    settings->sync();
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
