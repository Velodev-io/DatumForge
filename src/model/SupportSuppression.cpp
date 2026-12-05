#include "SupportSuppression.hpp"
#include "SupportEditing.hpp"
#include "features/IntentEdits.hpp"
#include "features/ModelingIntent.hpp"
#include <QSet>
#include <algorithm>
namespace cad::model {
using domain::check;
namespace {
struct Part {
    SupportDefinition supports;
    QCborArray intents, provenance;
    std::vector<evaluation::GraphNode> nodes; // Support graph nodes, legacy features included
    QStringList intentOrder;
    QHash<QString, QStringList> intentUses; // Objects each intent references
    QHash<QString, QString> units;          // Support node -> suppressible support
    QString unit(const QString &node) const {
        return units.value(node);
    }
    bool off(const QString &node) const {
        return supports.suppressed.contains(unit(node));
    }
};
Part read(const QCborMap &document) {
    Part p;
    p.supports = editableSupports(document);
    auto modeling = document.value("modeling").toMap();
    p.intents = modeling.value("intents").toArray();
    p.provenance = modeling.value("provenance").toArray();
    p.nodes = p.supports.nodes();
    for (auto &node : p.nodes)
        if (auto unit = p.supports.suppressionUnit(node.id); !unit.isEmpty())
            p.units.insert(node.id, unit);
    for (auto value : p.intents) {
        auto node = features::ModelingIntent::parse(value.toMap()).graphNode();
        QStringList uses;
        for (auto &r : node.references)
            if (!r.object.isEmpty() && !uses.contains(r.object))
                uses.append(r.object);
        p.intentUses.insert(node.id, uses);
        p.intentOrder.append(node.id);
    }
    return p;
}
QSet<QString> suppressedIntents(const QCborArray &intents) {
    QSet<QString> out;
    for (auto value : intents)
        if (value.toMap().value("suppressed").toBool())
            out.insert(value.toMap().value("id").toString());
    return out;
}
QStringList uses(const evaluation::GraphNode &node) {
    QStringList out;
    for (auto &r : node.references)
        if (!r.object.isEmpty())
            out.append(r.object);
    return out;
}
// Splits requested node ids into intents and suppressible supports.
void request(const Part &p, const QStringList &ids, QStringList &intents, QStringList &units) {
    for (auto &id : ids) {
        if (p.intentUses.contains(id)) {
            intents.append(id);
            continue;
        }
        auto unit = p.supports.suppressionUnit(id);
        check(!unit.isEmpty(), "ReferenceMissing",
              "Choose a sketch, curve, plane, axis or feature of this part");
        if (!units.contains(unit))
            units.append(unit);
    }
}
void note(QStringList &added, const QStringList &ids, const QString &id) {
    if (!ids.contains(id) && !added.contains(id))
        added.append(id);
}
} // namespace
PartSuppression suppressPart(const QCborMap &document, const QStringList &ids) {
    auto p = read(document);
    QStringList wanted, units, added;
    request(p, ids, wanted, units);
    for (auto &unit : units)
        if (!p.supports.suppressed.contains(unit))
            p.supports.suppressed.append(unit);
    const auto before = suppressedIntents(p.intents);
    for (bool changed = true; changed;) {
        changed = false;
        auto intentsOff = suppressedIntents(p.intents);
        // Supports using a suppressed support, or a feature this edit suppresses. Supports
        // next to a feature that was already suppressed rebuilt before and keep working.
        for (auto &node : p.nodes) {
            auto unit = p.unit(node.id);
            if (unit.isEmpty() || p.supports.suppressed.contains(unit))
                continue;
            auto objects = uses(node);
            if (std::any_of(objects.begin(), objects.end(), [&](const QString &object) {
                    return p.off(object) ||
                           (intentsOff.contains(object) && !before.contains(object));
                })) {
                p.supports.suppressed.append(unit);
                note(added, ids, unit);
                changed = true;
            }
        }
        // Features using a suppressed support; their own children follow in suppressIntents.
        for (auto &id : p.intentOrder) {
            auto objects = p.intentUses.value(id);
            if (!intentsOff.contains(id) &&
                std::any_of(objects.begin(), objects.end(),
                            [&](const QString &object) { return p.off(object); }))
                wanted.append(id);
        }
        if (wanted.isEmpty())
            continue;
        auto edit = features::suppressIntents(p.intents, p.provenance, wanted);
        wanted.clear();
        if (edit.intents == p.intents)
            continue;
        p.intents = edit.intents;
        changed = true;
        auto nowOff = suppressedIntents(p.intents);
        for (auto &id : p.intentOrder)
            if (nowOff.contains(id) && !intentsOff.contains(id))
                note(added, ids, id);
    }
    p.supports.map(); // Validates the suppressed list.
    return {p.supports, p.intents, added};
}
PartSuppression unsuppressPart(const QCborMap &document, const QStringList &ids, bool dependents) {
    auto p = read(document);
    QStringList wanted, units, added;
    request(p, ids, wanted, units);
    const auto before = suppressedIntents(p.intents);
    QSet<QString> activeUnits; // Supports this edit unsuppresses
    auto activate = [&](const QString &unit) {
        if (!p.supports.suppressed.removeAll(unit))
            return false;
        activeUnits.insert(unit);
        note(added, ids, unit);
        return true;
    };
    for (auto &unit : units) {
        p.supports.suppressed.removeAll(unit);
        activeUnits.insert(unit);
    }
    auto activeNode = [&](const QString &node) { return activeUnits.contains(p.unit(node)); };
    for (bool changed = true; changed;) {
        changed = false;
        auto intentsOff = suppressedIntents(p.intents);
        // Suppressed features an unsuppressed support needs, and with dependents the
        // suppressed features that use it.
        QStringList children;
        for (auto &node : p.nodes)
            if (activeNode(node.id))
                for (auto &object : uses(node))
                    if (intentsOff.contains(object))
                        wanted.append(object);
        if (dependents)
            for (auto &id : p.intentOrder) {
                auto objects = p.intentUses.value(id);
                if (intentsOff.contains(id) &&
                    std::any_of(objects.begin(), objects.end(), activeNode))
                    children.append(id);
            }
        for (auto [list, withDependents] :
             {std::pair{&wanted, dependents}, std::pair{&children, true}}) {
            if (list->isEmpty())
                continue;
            auto edit = features::unsuppressIntents(p.intents, p.provenance, *list, withDependents);
            list->clear();
            if (edit.intents != p.intents) {
                p.intents = edit.intents;
                changed = true;
            }
        }
        auto nowOff = suppressedIntents(p.intents);
        QSet<QString> activeIntents;
        for (auto &id : p.intentOrder)
            if (before.contains(id) && !nowOff.contains(id)) {
                activeIntents.insert(id);
                note(added, ids, id);
            }
        // Suppressed supports that unsuppressed supports and features need.
        for (auto &node : p.nodes)
            if (activeNode(node.id))
                for (auto &object : uses(node))
                    changed |= activate(p.unit(object));
        for (auto &id : activeIntents)
            for (auto &object : p.intentUses.value(id))
                changed |= activate(p.unit(object));
        if (!dependents)
            continue;
        // Suppressed supports that use an unsuppressed support or feature.
        for (auto &node : p.nodes) {
            auto unit = p.unit(node.id);
            if (unit.isEmpty() || !p.supports.suppressed.contains(unit))
                continue;
            auto objects = uses(node);
            if (std::any_of(objects.begin(), objects.end(), [&](const QString &object) {
                    return activeNode(object) || activeIntents.contains(object);
                }))
                changed |= activate(unit);
        }
    }
    p.supports.map();
    return {p.supports, p.intents, added};
}
} // namespace cad::model
