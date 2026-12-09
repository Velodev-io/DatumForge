#include "Plan.hpp"
#include "domain/Expressions.hpp"
#include "sketch/Dependencies.hpp"
#include <QSet>
#include <algorithm>
namespace cad::evaluation {
using domain::check;
using sketch::fields;
namespace {
QString symbol(QString id, QString key) {
    return "F_" + QString(id).remove('-') + "_" + key;
}
expression::Dimension dimension(QString key) {
    return key == "angle"   ? expression::angle
           : key == "count" ? expression::scalar
                            : expression::length;
}
QString literal(double value, QString key) {
    return QString::number(value, 'g', 17) + (key == "angle" ? " rad" : key == "count" ? "" : " m");
}
} // namespace
Plan::Plan(QCborArray sketches, QCborArray definitions,
           const QMap<QString, QMap<QString, QString>> &transientMembers) {
    auto all = features::parse(definitions);
    QMap<QString, int> index, owners;
    QMap<QString, QByteArray> sketchHashes;
    QMap<QString, QString> names;
    std::vector<sketch::Sketch> profiles;
    check(sketches.size() <= 32 && QCborValue(sketches).toCbor().size() <= 524288, "ResourceLimit",
          "Impact profile union exceeds bounded admission");
    for (auto value : sketches) {
        auto s = sketch::Sketch::parse(value.toMap());
        check(!sketchHashes.contains(s.id), "InvalidInput", "Duplicate profile identity");
        sketchHashes.insert(s.id, QCborValue(s.map()).toCbor(QCborValue::SortKeysInMaps));
        profiles.push_back(std::move(s));
    }
    for (size_t i = 0; i < all.size(); ++i) {
        auto &f = all[i];
        index.insert(f.id, int(i));
        owners.insert(f.id, int(i));
        for (int k = 1; k < 10; ++k)
            owners.insert(QUuid::createUuidV5(QUuid(f.id), QByteArray::number(k))
                              .toString(QUuid::WithoutBraces),
                          int(i));
        for (auto it = f.parameters.cbegin(); it != f.parameters.cend(); ++it)
            if (it.value().isDouble() || it.value().isInteger())
                names.insert(symbol(f.id, it.key().toString()),
                             literal(it.value().toDouble(), it.key().toString()));
        for (auto it = f.expressions.cbegin(); it != f.expressions.cend(); ++it)
            names.insert(symbol(f.id, it.key()), it.value());
    }
    QMap<QString, QString> lastWriter;
    std::vector<QStringList> deps(all.size());
    for (size_t i = 0; i < all.size(); ++i) {
        auto &f = all[i];
        auto &d = deps[i];
        auto add = [&](QString id) {
            if (!id.isEmpty() && !d.contains(id))
                d.append(id);
        };
        auto p = f.parameters;
        auto source = p.value("source").toString(), target = p.value("target").toString();
        if (!source.isEmpty()) {
            check(index.contains(source), "ReferenceMissing",
                  "Source feature is missing: " + source);
            add(source);
        }
        if (!target.isEmpty()) {
            check(owners.contains(target), "ReferenceMissing", "Target body owner is missing");
            add(all[owners[target]].id);
            add(lastWriter.value(target));
            lastWriter[target] = f.id;
        }
        if (p.value("operation").toString() == "NewBody")
            for (auto it = owners.cbegin(); it != owners.cend(); ++it)
                if (it.value() == int(i))
                    lastWriter[it.key()] = f.id;
        QRegularExpression reference("F_([0-9a-f]{32})_[A-Za-z][A-Za-z0-9_]*");
        for (auto expression : f.expressions) {
            auto matches = reference.globalMatch(expression);
            while (matches.hasNext()) {
                auto hex = matches.next().captured(1);
                auto id = QUuid::fromRfc4122(QByteArray::fromHex(hex.toLatin1()))
                              .toString(QUuid::WithoutBraces);
                check(index.contains(id), "ReferenceMissing", "Expression feature is missing");
                add(id);
            }
        }
        auto sketch = p.value("sketch").toString();
        check(sketch.isEmpty() || sketchHashes.contains(sketch), "ReferenceMissing",
              "Profile sketch is missing");
    }
    auto graphNodes = sketch::dependencyNodes(profiles);
    check(transientMembers.size() <= 32, "ResourceLimit",
          "Transient profile-member admission exceeded");
    for (auto it = transientMembers.cbegin(); it != transientMembers.cend(); ++it) {
        auto node = std::find_if(graphNodes.begin(), graphNodes.end(),
                                 [&](auto &n) { return n.id == it.key(); });
        check(node != graphNodes.end(), "ReferenceMissing", "Transient profile is missing");
        check(it->size() <= 256, "ResourceLimit", "Transient member admission exceeded");
        QCborMap declared;
        for (auto member = it->cbegin(); member != it->cend(); ++member) {
            domain::id(member.key());
            // A sketch edited after Convert Entities keeps a copy of each declared member;
            // the copy must have the declared role (the rebuild replaces it).
            check((member.value() == "Point" || member.value() == "Curve") &&
                      (!node->members.contains(member.key()) ||
                       node->members.value(member.key()) == member.value()),
                  "InvalidInput", "Transient member role/identity collision");
            node->members.insert(member.key(), member.value());
            declared.insert(member.key(), member.value());
        }
        sketchHashes[it.key()] = QCryptographicHash::hash(
            QCborValue(fields({{"definition", sketchHashes.value(it.key())},
                               {"declared-members", declared}}))
                .toCbor(QCborValue::SortKeysInMaps),
            QCryptographicHash::Sha256);
    }
    QStringList history;
    for (size_t i = 0; i < all.size(); ++i) {
        const auto &f = all[i];
        GraphNode node{f.id, "Feature", {}, {}};
        auto inputs = deps[i];
        auto profile = f.parameters.value("sketch").toString();
        if (!profile.isEmpty())
            inputs.append(profile);
        for (auto id : inputs) {
            domain::GeometryReference ref;
            ref.object = id;
            node.references.push_back(ref);
        }
        graphNodes.push_back(std::move(node));
        history.append(f.id);
    }
    geometryGraph = Graph(graphNodes, history);
    // Reference inputs are part of profile identity even before the worker has
    // recomputed the dependent's solved coordinates. Never reuse its old result
    // solely because those coordinates happen to be unchanged.
    for (auto id : geometryGraph.order()) {
        if (!sketchHashes.contains(id))
            continue;
        auto inputs = geometryGraph.dependencies(id);
        if (inputs.empty())
            continue;
        QCborArray upstream;
        for (auto source : inputs)
            upstream.append(sketchHashes.value(source));
        auto value = fields({{"sketch-dependencies", 1},
                             {"definition", sketchHashes.value(id)},
                             {"upstream", upstream}});
        sketchHashes[id] = QCryptographicHash::hash(
            QCborValue(value).toCbor(QCborValue::SortKeysInMaps), QCryptographicHash::Sha256);
    }
    expression::Environment environment(names, 1024);
    environment.validateAll();
    QMap<QString, QByteArray> fingerprints;
    for (size_t i = 0; i < all.size(); ++i) {
        auto f = all[i];
        for (auto it = f.expressions.cbegin(); it != f.expressions.cend(); ++it) {
            auto q = environment.name(symbol(f.id, it.key()));
            check(q.dimension == dimension(it.key()), "UnitMismatch",
                  "Feature expression has incorrect dimensions");
            if (it.key() == "count") {
                check(q.value == std::round(q.value), "InvalidInput",
                      "Pattern count must be an integer");
                f.parameters.insert(it.key(), qint64(q.value));
            } else
                f.parameters.insert(it.key(), q.value);
        }
        features::Feature::parse(f.map());
        auto semantic = f.map();
        semantic.remove(QStringLiteral("name"));
        QCborArray upstream;
        for (auto dep : deps[i])
            upstream.append(fingerprints.value(dep));
        auto bytes =
            QCborValue(
                fields({{"engine", "OCCT=7.9.2;part=2;SI;tol-mm=0.0001;fingerprint=1"},
                        {"definition", semantic},
                        {"sketch", sketchHashes.value(f.parameters.value("sketch").toString())},
                        {"upstream", upstream}}))
                .toCbor(QCborValue::SortKeysInMaps);
        auto hash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
        fingerprints[f.id] = hash;
        nodes.push_back({f, deps[i], hash});
    }
    for (auto &n : nodes) {
        auto affected = geometryGraph.descendants(n.feature.id);
        QStringList ordered;
        for (auto &candidate : nodes)
            if (affected.contains(candidate.feature.id))
                ordered.append(candidate.feature.id);
        descendants[n.feature.id] = ordered;
    }
}
QCborArray Plan::map() const {
    QCborArray out;
    for (auto &n : nodes)
        out.append(
            fields({{"id", n.feature.id},
                    {"dependencies", QCborArray::fromStringList(n.dependencies)},
                    {"fingerprint", n.fingerprint.toHex()},
                    {"descendants", QCborArray::fromStringList(descendants.value(n.feature.id))}}));
    return out;
}
QCborMap impact(QCborArray sketches, QCborArray before, QCborArray after) {
    Plan a(sketches, before), b(sketches, after);
    QMap<QString, QByteArray> hashes;
    for (auto &n : a.nodes)
        hashes[n.feature.id] = n.fingerprint;
    QCborArray changed, reused, deleted;
    for (auto &n : b.nodes) {
        (hashes.value(n.feature.id) == n.fingerprint ? reused : changed).append(n.feature.id);
        hashes.remove(n.feature.id);
    }
    for (auto id : hashes.keys())
        deleted.append(id);
    return fields(
        {{"affected", changed}, {"unaffected", reused}, {"deleted", deleted}, {"graph", b.map()}});
}
QCborArray change(QCborArray sketches, QCborArray before, QString action, QString id,
                  QCborMap options) {
    auto all = features::parse(before);
    Plan plan(sketches, before);
    int found = -1;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].id == id)
            found = int(i);
    check(found >= 0, "ReferenceMissing", "Feature to edit is missing");
    if (action == "Rename") {
        wire::keys(options, {"name"});
        all[found].name = domain::label(wire::text(options, "name"));
    } else if (action == "Suppress") {
        wire::keys(options, {"suppressed"});
        check(options.value("suppressed").isBool(), "InvalidInput",
              "Explicit suppression choice required");
        all[found].suppressed = options.value("suppressed").toBool();
    } else if (action == "Delete") {
        wire::keys(options, {"cascade"});
        check(options.value("cascade").isBool(), "InvalidInput",
              "Choose dependent deletion explicitly");
        auto descendants = plan.descendants.value(id);
        check(descendants.empty() || options.value("cascade").toBool(), "DependencyImpact",
              "Deletion affects dependent features; explicitly choose cascade");
        QSet<QString> remove{id};
        if (options.value("cascade").toBool())
            for (auto d : descendants)
                remove.insert(d);
        std::erase_if(all, [&](auto &f) { return remove.contains(f.id); });
    } else if (action == "Reorder") {
        wire::keys(options, {"index"});
        auto to = wire::integer(options, "index", all.size() - 1);
        auto f = all[found];
        all.erase(all.begin() + found);
        all.insert(all.begin() + to, f);
    } else
        throw domain::Error("UnsupportedOperation", "Unsupported history action");
    auto candidate = features::encode(all);
    Plan valid(sketches, candidate);
    return candidate;
}
QCborArray suppressFeatures(QCborArray sketches, QCborArray before, QString id, bool suppressed,
                            bool dependents, QStringList *changed) {
    auto all = features::parse(before);
    Plan plan(sketches, before);
    check(std::any_of(all.begin(), all.end(), [&](auto &f) { return f.id == id; }),
          "ReferenceMissing", "Feature to edit is missing");
    QSet<QString> targets{id};
    if (suppressed || dependents)
        for (auto &d : plan.descendants.value(id))
            targets.insert(d);
    if (!suppressed) {
        // A feature cannot be rebuilt without its parents.
        QMap<QString, QStringList> parents;
        for (auto &n : plan.nodes)
            parents.insert(n.feature.id, n.dependencies);
        QStringList pending(targets.begin(), targets.end());
        while (!pending.isEmpty())
            for (auto &parent : parents.value(pending.takeLast()))
                if (parents.contains(parent) && !targets.contains(parent)) {
                    targets.insert(parent);
                    pending.append(parent);
                }
    }
    for (auto &f : all)
        if (targets.contains(f.id) && f.suppressed != suppressed) {
            f.suppressed = suppressed;
            if (changed)
                changed->append(f.id);
        }
    auto candidate = features::encode(all);
    Plan valid(sketches, candidate);
    return candidate;
}
} // namespace cad::evaluation
