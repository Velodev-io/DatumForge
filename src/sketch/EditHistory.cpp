#include "LineEditing.hpp"
#include <QSet>
#include <cmath>
namespace cad::sketch {
QStringList lineEditModes() {
    return {"Trim to closest", "Trim away inside", "Trim away outside", "Dynamic extend",
            "Extend to apparent intersection"};
}
QStringList sketchEditModes() {
    return {"Trim to closest",
            "Trim away inside",
            "Trim away outside",
            "Dynamic extend",
            "Extend to apparent intersection",
            "Power trim",
            "Corner",
            "Fillet",
            "Chamfer",
            "Offset entities",
            "Linear pattern",
            "Circular pattern",
            "Mirror",
            "Dynamic mirror",
            "Move",
            "Copy",
            "Rotate",
            "Scale"};
}
namespace {
// CM2-B pattern definition: seeds, normalized parameters, skipped indices and the
// members of every surviving instance. Bounds mirror previewPattern.
void validatePatternDefinition(QString mode, const QCborMap &d, const QCborArray &descendants) {
    domain::check(mode == "Linear pattern" || mode == "Circular pattern", "InvalidInput",
                  "Only sketch patterns store a definition");
    wire::keys(d, {"version", "entities", "parameters", "skip", "instances"});
    domain::check(d.value("version").isInteger() && d.value("version").toInteger() == 1,
                  "IncompatibleSchema", "Unsupported sketch pattern definition version");
    auto seeds = d.value("entities"), params = d.value("parameters"), skip = d.value("skip"),
         instances = d.value("instances");
    domain::check(seeds.isArray() && !seeds.toArray().empty() && seeds.toArray().size() <= 64 &&
                      params.isMap() && skip.isArray() && skip.toArray().size() <= 63 &&
                      instances.isArray() && !instances.toArray().empty() &&
                      instances.toArray().size() <= 63,
                  "ResourceLimit", "Bounded sketch pattern definition required");
    QSet<QString> seen;
    for (auto v : seeds.toArray()) {
        domain::check(v.isString(), "InvalidInput", "Pattern seed identity required");
        domain::id(v.toString());
        domain::check(!seen.contains(v.toString()), "InvalidInput", "Duplicate pattern seed");
        seen.insert(v.toString());
    }
    QStringList keys =
        mode == "Linear pattern"
            ? QStringList{"count1", "count2", "spacing1", "spacing2", "angle1", "angle2"}
            : QStringList{"count", "angle", "center_x", "center_y", "equal_spacing", "spacing"};
    auto pm = params.toMap();
    for (auto k : pm.keys()) {
        // Display instance count is optional; a definition without it shows no count.
        domain::check(k.isString() &&
                          (keys.contains(k.toString()) || k.toString() == "display_count"),
                      "InvalidInput", "Unknown sketch pattern parameter");
        auto v = pm.value(k);
        domain::check(k.toString() == "equal_spacing" || k.toString() == "display_count"
                          ? v.isBool()
                          : (v.isInteger() || v.isDouble()) && std::isfinite(v.toDouble()) &&
                                std::abs(v.toDouble()) <= 1e3,
                      "InvalidInput", "Finite sketch pattern parameter required");
    }
    for (auto k : keys)
        domain::check(k == "spacing" || pm.contains(k), "InvalidInput",
                      "Complete sketch pattern parameters required");
    int total = mode == "Linear pattern"
                    ? int(pm.value("count1").toInteger() * pm.value("count2").toInteger())
                    : int(pm.value("count").toInteger());
    domain::check(total >= 2 && total <= 64, "ResourceLimit", "Bounded pattern count required");
    QSet<qint64> skipped;
    for (auto v : skip.toArray()) {
        domain::check(v.isInteger() && v.toInteger() >= 1 && v.toInteger() < total &&
                          !skipped.contains(v.toInteger()),
                      "InvalidInput", "Skipped pattern instance out of range");
        skipped.insert(v.toInteger());
    }
    QSet<QString> members, claimed;
    for (auto v : descendants)
        members.insert(v.toString());
    QSet<qint64> used;
    int count = 0;
    for (auto v : instances.toArray()) {
        domain::check(v.isMap(), "InvalidInput", "Pattern instance record required");
        auto m = v.toMap();
        wire::keys(m, {"index", "members"});
        auto index = m.value("index");
        domain::check(index.isInteger() && index.toInteger() >= 1 && index.toInteger() < total &&
                          !skipped.contains(index.toInteger()) && !used.contains(index.toInteger()),
                      "InvalidInput", "Pattern instance index out of range");
        used.insert(index.toInteger());
        auto ids = m.value("members");
        domain::check(ids.isArray() && ids.toArray().size() == seeds.toArray().size(),
                      "InvalidInput", "Pattern instance must copy every seed");
        for (auto id : ids.toArray()) {
            domain::check(id.isString() && members.contains(id.toString()) &&
                              !claimed.contains(id.toString()),
                          "InvalidInput", "Pattern instance members must be edit descendants");
            claimed.insert(id.toString());
            ++count;
        }
    }
    domain::check(count == descendants.size(), "InvalidInput",
                  "Pattern descendants must be its instance members");
}
} // namespace
void validateEditHistory(const Sketch &s, QSet<QString> &ids) {
    domain::check(s.edits.size() <= 64, "ResourceLimit", "At most 64 sketch edit records");
    for (auto value : s.edits) {
        domain::check(value.isMap(), "InvalidInput", "Sketch edit record required");
        auto m = value.toMap();
        if (m.contains(QStringLiteral("definition")))
            wire::keys(
                m, {"id", "mode", "source", "descendants", "removed_constraints", "definition"});
        else
            wire::keys(m, {"id", "mode", "source", "descendants", "removed_constraints"});
        auto id = wire::text(m, "id");
        domain::id(id);
        domain::check(!ids.contains(id), "InvalidInput", "Duplicate sketch edit identity");
        ids.insert(id);
        domain::id(wire::text(m, "source"));
        domain::check(sketchEditModes().contains(wire::text(m, "mode")), "InvalidInput",
                      "Unsupported sketch edit mode");
        for (auto key : {"descendants", "removed_constraints"}) {
            auto v = m.value(QLatin1String(key));
            domain::check(v.isArray() &&
                              v.toArray().size() <= (QString(key) == "descendants" ? 256 : 512),
                          "ResourceLimit", "Bounded sketch edit mappings required");
            domain::check(QString(key) != "descendants" || !v.toArray().empty(), "InvalidInput",
                          "Edit requires a surviving descendant");
            QSet<QString> seen;
            for (auto item : v.toArray()) {
                domain::check(item.isString(), "InvalidInput", "Mapped semantic ID required");
                domain::id(item.toString());
                domain::check(!seen.contains(item.toString()), "InvalidInput",
                              "Duplicate edit mapping");
                seen.insert(item.toString());
            }
        }
        if (m.contains(QStringLiteral("definition"))) {
            domain::check(m.value("definition").isMap(), "InvalidInput",
                          "Sketch pattern definition must be a map");
            validatePatternDefinition(wire::text(m, "mode"), m.value("definition").toMap(),
                                      m.value("descendants").toArray());
        }
    }
}
} // namespace cad::sketch
