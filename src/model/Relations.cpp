#include "Relations.hpp"
#include "History.hpp"
#include "Supports.hpp"
#include "features/ModelingIntent.hpp"
#include "sketch/Sketch.hpp"
#include <QCborArray>
#include <QHash>
#include <QSet>
#include <cmath>
#include <functional>
namespace cad::model {
namespace {
struct Stage {
    QString target;          // Stage of the body it modifies; empty for a new body
    bool provenance = false; // The accepted rebuild recorded its topology
    QSet<QString> produced;  // Tokens it generated or modified
};
// The principal plane a sketch frame lies on, if any.
QString principalPlane(const sketch::Frame &f) {
    auto &u = f.u, &v = f.v, &o = f.origin;
    sketch::Vec3 n{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    auto zero = [](double x) { return std::abs(x) < 1e-9; };
    if (!zero(o[0] * n[0] + o[1] * n[1] + o[2] * n[2]))
        return {};
    // Normal along Z, Y or X: Front (XY), Top (XZ) or Right (YZ) Plane.
    for (auto [axis, plane] : {std::pair{2, "XY"}, std::pair{1, "XZ"}, std::pair{0, "YZ"}}) {
        bool along = !zero(n[size_t(axis)]);
        for (int other = 0; other < 3; ++other)
            if (other != axis && !zero(n[size_t(other)]))
                along = false;
        if (along)
            return "principal/" + QString(plane);
    }
    return {};
}
} // namespace
Relations parentChild(const QCborMap &d, const QString &id) {
    Relations out;
    if (d.value("type").toString() != "Part")
        return out;
    try {
        SupportDefinition support;
        if (d.contains(QStringLiteral("model_supports")))
            support = SupportDefinition::parse(d.value("model_supports").toMap());
        else {
            support.sketches = d.value("sketches").toArray();
            support.features = d.value("features").toArray();
        }
        QHash<QString, std::vector<domain::GeometryReference>> references;
        QHash<QString, QString> conversions; // Convert Entities id -> its sketch
        for (auto &node : support.nodes())
            references.insert(node.id, node.references);
        for (auto &c : support.conversions)
            conversions.insert(c.id, c.sketch);
        for (auto &datum : support.datums)
            if (datum.mode == "Principal")
                for (auto &output : datum.outputs())
                    conversions.insert(
                        output,
                        "principal/" +
                            datum.parameters
                                .value(QString(datum.kind == "DatumPlane" ? "plane" : "axis"))
                                .toString());
        QHash<QString, Stage> stages;
        auto modeling = d.value("modeling").toMap();
        for (auto value : modeling.value("intents").toArray()) {
            auto intent = features::ModelingIntent::parse(value.toMap());
            auto node = intent.graphNode();
            references.insert(node.id, node.references);
            auto target = intent.map().value("target").toMap();
            stages[node.id].target = target.value("source").toMap().value("object").toString();
        }
        for (auto value : modeling.value("provenance").toArray()) {
            auto p = value.toMap();
            auto history = p.value("history").toArray();
            if (history.empty())
                continue;
            auto &stage = stages[p.value("feature").toString()];
            stage.provenance = true;
            for (auto h : history)
                for (auto key : {"generated", "modified"})
                    for (auto t : h.toMap().value(QString::fromLatin1(key)).toArray())
                        stage.produced.insert(t.toString());
        }
        // The feature that created the body of `stage`.
        auto creator = [&](QString stage) {
            QSet<QString> seen;
            while (stages.contains(stage) && !stages.value(stage).target.isEmpty() &&
                   !seen.contains(stage)) {
                seen.insert(stage);
                stage = stages.value(stage).target;
            }
            return stage;
        };
        // The feature that last generated or modified `token` at or before `stage`.
        auto producer = [&](QString stage, const QString &token) {
            QSet<QString> seen;
            while (stages.contains(stage) && !seen.contains(stage)) {
                seen.insert(stage);
                auto &s = stages[stage];
                if (!s.provenance || s.produced.contains(token) || s.target.isEmpty())
                    return stage;
                stage = s.target;
            }
            return stage;
        };
        QHash<QString, QString> planes;
        for (auto &s : sketch::parse(support.sketches))
            planes.insert(s.id, principalPlane(s.frame));
        for (auto &a : support.attachments)
            planes.remove(a.sketch);
        // Conversions are not FeatureManager rows: their sources belong to the sketch.
        std::function<void(const QString &, QStringList &, QSet<QString> &)> parentsOf =
            [&](const QString &node, QStringList &result, QSet<QString> &seen) {
                if (seen.contains(node))
                    return;
                seen.insert(node);
                auto add = [&](const QString &parent) {
                    if (!parent.isEmpty() && parent != node && !result.contains(parent))
                        result.append(parent);
                };
                if (planes.contains(node))
                    add(planes.value(node));
                for (auto &r : references.value(node)) {
                    auto object = r.object;
                    if (object.isEmpty() || object == node)
                        continue;
                    if (conversions.contains(object)) {
                        auto mapped = conversions.value(object);
                        if (mapped.startsWith("principal/"))
                            add(mapped);
                        else if (mapped == node)
                            parentsOf(object, result, seen);
                        else
                            add(mapped);
                    } else if (stages.contains(object))
                        add(r.topology.isEmpty() ? creator(object) : producer(object, r.topology));
                    else
                        add(object);
                }
            };
        auto direct = [&](const QString &node) {
            QStringList result;
            QSet<QString> seen;
            parentsOf(node, result, seen);
            return result;
        };
        // History order, so both lists read like the FeatureManager.
        QStringList order;
        std::function<void(const std::vector<HistoryItem> &)> scan =
            [&](const std::vector<HistoryItem> &items) {
                for (auto &item : items) {
                    for (auto &child : item.children)
                        order.append(child.id);
                    order.append(item.id);
                }
            };
        scan(partHistory(d));
        auto parents = direct(id);
        for (auto &p : parents)
            if (p.startsWith("principal/"))
                out.parents.append(p);
        for (auto &node : order) {
            if (parents.contains(node))
                out.parents.append(node);
            if (node != id && direct(node).contains(id))
                out.children.append(node);
        }
    } catch (...) {
        return {};
    }
    return out;
}
} // namespace cad::model
