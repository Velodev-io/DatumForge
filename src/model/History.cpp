#include "History.hpp"
#include "DerivedCurve.hpp"
#include "Supports.hpp"
#include "features/Model.hpp"
#include "features/ModelingIntent.hpp"
#include "sketch/SpatialSketch.hpp"
#include <QCborArray>
#include <QHash>
#include <QSet>
#include <functional>
namespace cad::model {
QString defaultFeatureLabel(const QString &kind, const QString &operation) {
    bool cut = operation == "Cut";
    if (kind == "Extrude")
        return cut ? "Cut-Extrude" : "Boss-Extrude";
    if (kind == "Revolve" || kind == "Sweep" || kind == "Loft")
        return cut ? "Cut-" + kind : kind;
    if (kind == "LinearPattern")
        return "LPattern";
    if (kind == "CircularPattern")
        return "CirPattern";
    if (kind == "CosmeticThread")
        return "Cosmetic Thread";
    if (kind == "ProjectedCurve")
        return "Curve";
    if (kind == "HelixSpiral")
        return "Helix/Spiral";
    if (kind == "DatumPlane")
        return "Plane";
    if (kind == "DatumAxis")
        return "Axis";
    if (kind == "SpatialSketch")
        return "3DSketch";
    return kind.isEmpty() ? QStringLiteral("Feature") : kind;
}
namespace {
struct Node {
    HistoryItem item;
    QStringList dependencies;
};
// Stored names are kept when the user (or an earlier milestone) chose one.
// Placeholder names fall back to SolidWorks numbering per label.
QString label(QHash<QString, int> &counters, const QString &stored, const QString &base,
              const QString &placeholder = {}, const QString &kind = {}) {
    int number = ++counters[base];
    // Earlier editors stored the bare kind ("Extrude") as a placeholder name.
    if (!stored.trimmed().isEmpty() && stored != placeholder && (kind.isEmpty() || stored != kind))
        return stored;
    return base + QString::number(number);
}
std::vector<HistoryItem> storedOrder(const QCborMap &d) {
    std::vector<HistoryItem> result;
    QHash<QString, int> counters;
    for (auto value : d.value("sketches").toArray()) {
        auto s = value.toMap();
        result.push_back({s.value("id").toString(),
                          "Sketch",
                          "Sketch",
                          label(counters, s.value("name").toString(), "Sketch", {}, "Sketch"),
                          false,
                          {}});
    }
    for (auto value : d.value("features").toArray()) {
        auto f = value.toMap();
        auto kind = f.value("kind").toString();
        auto op = f.value("parameters").toMap().value("operation").toString();
        result.push_back({f.value("id").toString(),
                          "Feature",
                          kind,
                          label(counters, f.value("name").toString(), defaultFeatureLabel(kind, op),
                                "Feature", kind),
                          f.value("suppressed").toBool(),
                          {}});
    }
    for (auto value : d.value("modeling").toMap().value("intents").toArray()) {
        auto m = value.toMap();
        auto kind = m.value("kind").toString();
        result.push_back({m.value("id").toString(), "Intent", kind,
                          label(counters, m.value("name").toString(),
                                defaultFeatureLabel(kind, m.value("operation").toString())),
                          m.value("suppressed").toBool(), m.value("rolled_back").toBool()});
    }
    return result;
}
} // namespace
std::vector<HistoryItem> partHistory(const QCborMap &d) {
    if (d.value("type").toString() != "Part")
        return {};
    try {
        SupportDefinition support;
        bool explicitHistory = d.contains(QStringLiteral("model_supports"));
        if (explicitHistory)
            support = SupportDefinition::parse(d.value("model_supports").toMap());
        else {
            support.sketches = d.value("sketches").toArray();
            support.features = d.value("features").toArray();
        }
        auto graphNodes = support.nodes();
        QHash<QString, Node> nodes;
        QStringList conversionIds;
        for (auto &c : support.conversions)
            conversionIds.append(c.id);
        for (auto &g : graphNodes) {
            Node n;
            n.item.id = g.id;
            n.item.role = g.kind;
            for (auto &ref : g.references)
                if (!ref.object.isEmpty() && !n.dependencies.contains(ref.object))
                    n.dependencies.append(ref.object);
            nodes.insert(g.id, n);
        }
        // Convert Entities outputs belong to their sketch; the sketch itself carries them.
        QHash<QString, QString> conversionSketch;
        for (auto &c : support.conversions)
            conversionSketch.insert(c.id, c.sketch);

        QHash<QString, int> counters;
        QHash<QString, QString> sketchNames, spatialNames;
        for (auto value : support.sketches) {
            auto s = value.toMap();
            sketchNames.insert(s.value("id").toString(), s.value("name").toString());
        }
        for (auto &s : sketch::parseSpatial(support.spatial_sketches))
            spatialNames.insert(s.id, s.name);
        QHash<QString, const QCborMap *> featureMaps;
        std::vector<QCborMap> featureStore;
        featureStore.reserve(size_t(support.features.size()));
        for (auto value : support.features)
            featureStore.push_back(value.toMap());
        for (auto &f : featureStore)
            featureMaps.insert(f.value("id").toString(), &f);
        QHash<QString, DerivedCurve> curves;
        for (auto &c : parseDerivedCurves(support.derived_curves))
            curves.insert(c.id, c);
        QHash<QString, QString> datumKinds;
        for (auto &datum : support.datums)
            for (auto &id : datum.outputs())
                datumKinds.insert(id, datum.kind);

        // Modeling intents rebuild after every legacy feature (see evaluateModeling).
        QStringList intentOrder;
        QString previousSolid;
        for (auto &g : graphNodes)
            if (g.kind == "Feature")
                previousSolid = g.id;
        for (auto value : d.value("modeling").toMap().value("intents").toArray()) {
            auto m = value.toMap();
            auto intent = features::ModelingIntent::parse(m);
            auto g = intent.graphNode();
            Node n;
            n.item.id = g.id;
            n.item.role = "Intent";
            n.item.type = m.value("kind").toString();
            n.item.name = m.value("name").toString();
            n.item.suppressed = m.value("suppressed").toBool();
            n.item.rolledBack = m.value("rolled_back").toBool();
            if (!previousSolid.isEmpty())
                n.dependencies.append(previousSolid);
            for (auto &ref : g.references)
                if (!ref.object.isEmpty() && !n.dependencies.contains(ref.object))
                    n.dependencies.append(ref.object);
            previousSolid = g.id;
            nodes.insert(g.id, n);
            intentOrder.append(g.id);
        }

        // Visit non-sketch nodes in stored order (explicit history when present), then
        // intents. Sketches are pulled in by their first consumer, so each profile lands
        // immediately before the feature that uses it; unused sketches follow at the end.
        // Stored history cannot place a sketch relative to an intent, so it is not used
        // for sketches.
        QStringList priority;
        QStringList stored = explicitHistory ? support.history : QStringList{};
        if (stored.isEmpty())
            for (auto &g : graphNodes)
                stored.append(g.id);
        for (auto &id : stored)
            if (nodes.contains(id) && nodes.value(id).item.role != "Sketch" &&
                nodes.value(id).item.role != "SpatialSketch")
                priority.append(id);
        priority += intentOrder;
        for (auto &g : graphNodes)
            if (!priority.contains(g.id))
                priority.append(g.id);

        QStringList ordered;
        QSet<QString> visiting;
        std::function<void(const QString &)> visit = [&](const QString &id) {
            if (ordered.contains(id) || visiting.contains(id) || !nodes.contains(id))
                return;
            visiting.insert(id);
            for (auto &dep : nodes.value(id).dependencies)
                visit(dep);
            visiting.remove(id);
            ordered.append(id);
        };
        // SolidWorks rollback bar: rows above the bar first, then the rolled-back rows. Nothing
        // above the bar depends on a rolled-back row, so this keeps the rebuild order and the
        // bar separates one contiguous tail.
        auto rolledBack = [&](const QString &id) {
            return nodes.value(id).item.role == "Intent" ? nodes.value(id).item.rolledBack
                                                         : support.nodeRolledBack(id);
        };
        for (auto &id : priority)
            if (!rolledBack(id))
                visit(id);
        for (auto &id : priority)
            visit(id);

        // Name every node in rebuild order so numbering matches the FeatureManager.
        for (auto &id : ordered) {
            auto &item = nodes[id].item;
            if (item.role == "Sketch") {
                item.type = "Sketch";
                item.name = label(counters, sketchNames.value(id), "Sketch", {}, "Sketch");
            } else if (item.role == "SpatialSketch") {
                item.type = "SpatialSketch";
                item.name = label(counters, spatialNames.value(id), "3DSketch", "3D Sketch");
            } else if (item.role == "Feature") {
                auto *f = featureMaps.value(id);
                item.type = f ? f->value("kind").toString() : QString();
                auto op =
                    f ? f->value("parameters").toMap().value("operation").toString() : QString();
                item.operation = op;
                item.name = label(counters, f ? f->value("name").toString() : QString(),
                                  defaultFeatureLabel(item.type, op), "Feature", item.type);
                item.suppressed = f && f->value("suppressed").toBool();
            } else if (item.role == "Intent") {
                QString op;
                for (auto value : d.value("modeling").toMap().value("intents").toArray())
                    if (value.toMap().value("id").toString() == id)
                        op = value.toMap().value("operation").toString();
                item.operation = op;
                // A stored intent name is always the user's (SP-L); none means tree order.
                item.name = label(counters, item.name, defaultFeatureLabel(item.type, op));
            } else if (item.role == "DatumPlane" || item.role == "DatumAxis") {
                item.type = datumKinds.value(id, item.role);
                item.name = label(counters, {}, defaultFeatureLabel(item.role, {}));
            } else if (item.role == "DerivedCurve") {
                if (curves.contains(id)) {
                    auto c = curves.value(id);
                    item.type = c.kind;
                    item.name =
                        label(counters, c.name, defaultFeatureLabel(c.kind, {}), "DerivedCurve");
                } else
                    item.type = "Conversion";
            }
            // SP-Q/SP-R: suppressed and rolled-back sketches, curves and datums.
            if (item.role != "Feature" && item.role != "Intent") {
                item.suppressed = support.nodeSuppressed(id);
                item.rolledBack = support.nodeRolledBack(id);
            }
        }

        // Absorb planar profile sketches into their first solid consumer.
        QHash<QString, QString> absorbedBy;
        for (auto &id : ordered) {
            auto &n = nodes[id];
            if (n.item.role != "Feature" && n.item.role != "Intent")
                continue;
            for (auto &dep : n.dependencies) {
                if (!nodes.contains(dep) || nodes.value(dep).item.role != "Sketch" ||
                    absorbedBy.contains(dep))
                    continue;
                bool earlierUse = false;
                for (auto &other : ordered) {
                    if (other == id)
                        break;
                    if (nodes.value(other).dependencies.contains(dep))
                        earlierUse = true;
                }
                if (!earlierUse)
                    absorbedBy.insert(dep, id);
            }
        }
        std::vector<HistoryItem> result;
        for (auto &id : ordered) {
            auto item = nodes.value(id).item;
            if (absorbedBy.contains(id) || item.type == "Conversion" ||
                conversionSketch.contains(id))
                continue;
            for (auto &child : ordered)
                if (absorbedBy.value(child) == id)
                    item.children.push_back(nodes.value(child).item);
            result.push_back(item);
        }
        return result;
    } catch (...) {
        return storedOrder(d);
    }
}
QHash<QString, QString> featureNames(const QCborMap &d) {
    QHash<QString, QString> names;
    std::function<void(const std::vector<HistoryItem> &)> scan =
        [&](const std::vector<HistoryItem> &items) {
            for (auto &item : items) {
                names.insert(item.id, item.name);
                scan(item.children);
            }
        };
    scan(partHistory(d));
    return names;
}
QCborArray keepFeatureNames(const QCborMap &d, const QCborArray &intents,
                            const QHash<QString, QString> &wanted) {
    auto before = featureNames(d);
    // Tree-order names of the new list: a stored name does not change other numbers.
    QCborArray unnamed;
    for (auto value : intents)
        unnamed.append(features::ModelingIntent::withName(value.toMap(), {}));
    auto after = d;
    auto modeling = after.value("modeling").toMap();
    modeling.insert(QStringLiteral("intents"), unnamed);
    after.insert(QStringLiteral("modeling"), modeling);
    auto natural = featureNames(after);
    QCborArray out;
    for (auto value : intents) {
        auto intent = value.toMap();
        auto id = intent.value("id").toString();
        auto name = wanted.value(id, before.value(id)).trimmed();
        auto stored = features::ModelingIntent::parse(intent).name();
        if (name.isEmpty() || name == stored)
            out.append(intent);
        else
            out.append(features::ModelingIntent::withName(
                intent, name == natural.value(id) ? QString() : name));
    }
    return out;
}
QString nextFeatureName(const QCborMap &d, const QString &kind, const QString &operation) {
    auto base = defaultFeatureLabel(kind, operation);
    int highest = 0;
    std::function<void(const std::vector<HistoryItem> &)> scan =
        [&](const std::vector<HistoryItem> &items) {
            for (auto &item : items) {
                if (item.name.startsWith(base)) {
                    bool numeric = false;
                    int n = item.name.mid(base.size()).toInt(&numeric);
                    if (numeric)
                        highest = std::max(highest, n);
                }
                scan(item.children);
            }
        };
    scan(partHistory(d));
    return base + QString::number(highest + 1);
}
} // namespace cad::model
