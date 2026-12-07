#include "IntentEdits.hpp"
#include "ModelingIntent.hpp"
#include <QSet>
#include <algorithm>
namespace cad::features {
namespace {
struct Info {
    QString id;
    QCborMap map;
    bool suppressed = false;
    QString targetSource; // Stage named by the {source, body} target; empty for a new body.
    std::vector<domain::GeometryReference> references;
    QSet<QString> bodySources; // Stages used as whole bodies ({source, body} maps).
};
// Topology each intent generated or modified in the accepted rebuild. Missing for intents
// without kernel history (suppressed ones): their topology use is always a dependency.
using Produced = QMap<QString, QSet<QString>>;
Produced produced(const QCborArray &provenance) {
    Produced out;
    for (auto v : provenance) {
        auto p = v.toMap();
        auto history = p.value("history").toArray();
        if (history.empty())
            continue;
        auto &tokens = out[p.value("feature").toString()];
        for (auto h : history)
            for (auto key : {"generated", "modified"})
                for (auto t : h.toMap().value(QString::fromLatin1(key)).toArray())
                    tokens.insert(t.toString());
    }
    return out;
}
bool bodyMap(const QCborMap &m) {
    return m.size() == 2 && m.value("source").isMap() && m.contains(QStringLiteral("body"));
}
bool referenceMap(const QCborMap &m) {
    return m.value("object").isString() && m.value("role").isString();
}
void collectBodies(const QCborValue &v, QSet<QString> &out) {
    if (v.isMap()) {
        auto m = v.toMap();
        if (bodyMap(m))
            out.insert(m.value("source").toMap().value("object").toString());
        for (auto it = m.cbegin(); it != m.cend(); ++it)
            collectBodies(it.value(), out);
    } else if (v.isArray())
        for (auto item : v.toArray())
            collectBodies(item, out);
}
// Whether `r` (to `parent`) can resolve without the topology `parent` produced.
bool unchangedTopology(const domain::GeometryReference &r, const Produced &made,
                       const QString &parent) {
    return !r.topology.isEmpty() && made.contains(parent) &&
           !made.value(parent).contains(r.topology);
}
// Moves uses of a deleted modifying stage that do not need its own result onto its target:
// whole-body uses to the target body, unchanged topology to the target stage.
QCborValue retarget(const QCborValue &v, const QString &from, const QCborMap &to,
                    const Produced &made) {
    if (v.isMap()) {
        auto m = v.toMap();
        if (bodyMap(m) && m.value("source").toMap().value("object").toString() == from)
            return to;
        if (referenceMap(m) && m.value("object").toString() == from &&
            unchangedTopology(domain::GeometryReference::parse(m), made, from)) {
            m.insert(QStringLiteral("object"),
                     to.value("source").toMap().value("object").toString());
            return m;
        }
        QCborMap out;
        for (auto it = m.cbegin(); it != m.cend(); ++it)
            out.insert(it.key(), retarget(it.value(), from, to, made));
        return out;
    }
    if (v.isArray()) {
        QCborArray a;
        for (auto item : v.toArray())
            a.append(retarget(item, from, to, made));
        return a;
    }
    return v;
}
Info read(const QCborMap &map) {
    auto intent = ModelingIntent::parse(map);
    Info i;
    i.map = intent.map();
    i.id = i.map.value("id").toString();
    i.suppressed = intent.suppressed();
    auto target = i.map.value("target");
    if (target.isMap() && bodyMap(target.toMap()))
        i.targetSource = target.toMap().value("source").toMap().value("object").toString();
    i.references = intent.graphNode().references;
    collectBodies(i.map, i.bodySources);
    return i;
}
std::vector<Info> readAll(const QCborArray &intents) {
    std::vector<Info> out;
    for (auto v : intents)
        out.push_back(read(v.toMap()));
    return out;
}
QCborArray write(const std::vector<Info> &list) {
    QCborArray out;
    for (auto &i : list)
        out.append(ModelingIntent::withSuppression(i.map, i.suppressed));
    return out;
}
// For each intent that would fail to rebuild, the intents it needs: earlier suppressed
// intents whose own result it uses (or whose body, when they leave none), and intents of
// `known` that are no longer in the list.
QMap<QString, QStringList> broken(const std::vector<Info> &list, const QSet<QString> &known,
                                  const Produced &made) {
    QSet<QString> present, suppressed, bodyless;
    QMap<QString, QStringList> out;
    auto need = [&](const QString &child, const QString &parent) {
        if (!out[child].contains(parent))
            out[child].append(parent);
    };
    for (auto &i : list) {
        for (auto &r : i.references) {
            if (r.object == i.id || !known.contains(r.object))
                continue;
            if (!present.contains(r.object)) {
                need(i.id, r.object);
                continue;
            }
            if (i.suppressed || !suppressed.contains(r.object))
                continue;
            bool passes = !bodyless.contains(r.object) &&
                          (r.role == "Object" ? i.bodySources.contains(r.object)
                                              : unchangedTopology(r, made, r.object));
            if (!passes)
                need(i.id, r.object);
        }
        if (i.suppressed) {
            suppressed.insert(i.id);
            // A suppressed modifying feature passes its target body through unchanged.
            bool body = !i.targetSource.isEmpty() &&
                        (!known.contains(i.targetSource) ||
                         (present.contains(i.targetSource) && !bodyless.contains(i.targetSource)));
            if (!body)
                bodyless.insert(i.id);
        }
        present.insert(i.id);
    }
    return out;
}
// broken() without the needs already present in the accepted list, which rebuilt: an intent
// that already works next to a suppressed parent keeps working.
struct Breakage {
    QSet<QString> known;
    Produced made;
    QMap<QString, QStringList> accepted;
    Breakage(const std::vector<Info> &list, const QCborArray &provenance)
        : made(produced(provenance)) {
        for (auto &i : list)
            known.insert(i.id);
        accepted = broken(list, known, made);
    }
    QMap<QString, QStringList> operator()(const std::vector<Info> &list) const {
        QMap<QString, QStringList> out;
        auto all = broken(list, known, made);
        for (auto it = all.cbegin(); it != all.cend(); ++it)
            for (auto &parent : it.value())
                if (!accepted.value(it.key()).contains(parent))
                    out[it.key()].append(parent);
        return out;
    }
};
} // namespace
IntentEdit suppressIntents(const QCborArray &intents, const QCborArray &provenance,
                           const QStringList &requested) {
    auto list = readAll(intents);
    Breakage failures(list, provenance);
    QStringList added;
    for (auto &i : list)
        if (requested.contains(i.id))
            i.suppressed = true;
    for (bool changed = true; changed;) {
        changed = false;
        auto failing = failures(list);
        for (auto &i : list)
            if (!i.suppressed && failing.contains(i.id)) {
                i.suppressed = changed = true;
                added.append(i.id);
            }
    }
    return {write(list), added};
}
IntentEdit unsuppressIntents(const QCborArray &intents, const QCborArray &provenance,
                             const QStringList &requested, bool dependents) {
    auto list = readAll(intents);
    Breakage failures(list, provenance);
    QSet<QString> active;
    QStringList added;
    auto activate = [&](Info &i) {
        i.suppressed = false;
        active.insert(i.id);
        added.append(i.id);
    };
    for (auto &i : list)
        if (requested.contains(i.id)) {
            i.suppressed = false;
            active.insert(i.id);
        }
    for (bool changed = true; changed;) {
        changed = false;
        // A feature cannot rebuild without its parents: unsuppress them too.
        auto failing = failures(list);
        for (auto it = failing.cbegin(); it != failing.cend(); ++it)
            if (active.contains(it.key()))
                for (auto &i : list)
                    if (i.suppressed && it.value().contains(i.id)) {
                        activate(i);
                        changed = true;
                    }
        if (!dependents)
            continue;
        for (auto &i : list)
            if (i.suppressed && std::any_of(i.references.begin(), i.references.end(),
                                            [&](auto &r) { return active.contains(r.object); })) {
                activate(i);
                changed = true;
            }
    }
    return {write(list), added};
}
IntentEdit deleteIntents(const QCborArray &intents, const QCborArray &provenance,
                         const QStringList &requested, bool children) {
    auto list = readAll(intents);
    Breakage failures(list, provenance);
    QStringList added;
    QMap<QString, QCborMap> replaced; // Deleted modifying stage -> the stage it modified.
    auto remove = [&](const QString &id) {
        auto it = std::find_if(list.begin(), list.end(), [&](auto &i) { return i.id == id; });
        if (it == list.end())
            return;
        auto target = it->map.value("target").toMap();
        auto source = it->targetSource;
        list.erase(it);
        if (source.isEmpty())
            return;
        // The stage it modified may itself be deleted already: follow to a remaining one.
        for (; replaced.contains(source);
             source = target.value("source").toMap().value("object").toString())
            target = replaced.value(source);
        replaced.insert(id, target);
        for (auto &i : list) {
            // Move an intent only when every use of the deleted stage can move; otherwise
            // it keeps the missing reference and is a child.
            bool movable = std::all_of(i.references.begin(), i.references.end(), [&](auto &r) {
                return r.object != id ||
                       (r.role == "Object" ? i.bodySources.contains(id)
                                           : unchangedTopology(r, failures.made, id));
            });
            if (!movable)
                continue;
            auto moved = retarget(i.map, id, target, failures.made).toMap();
            if (moved != i.map) {
                bool suppressed = i.suppressed;
                i = read(moved);
                i.suppressed = suppressed;
            }
        }
    };
    for (auto &id : requested)
        remove(id);
    for (bool changed = true; changed;) {
        changed = false;
        auto failing = failures(list);
        for (auto it = failing.cbegin(); it != failing.cend(); ++it) {
            if (added.contains(it.key()))
                continue;
            added.append(it.key());
            if (children) {
                remove(it.key());
                changed = true;
                break; // The list changed; recompute.
            }
        }
    }
    return {write(list), added};
}
QCborArray rollIntents(const QCborArray &intents, const QString &first) {
    QCborArray out;
    bool rolling = false;
    for (auto v : intents) {
        auto map = v.toMap();
        rolling |= !first.isEmpty() && map.value("id").toString() == first;
        out.append(ModelingIntent::withRollback(map, rolling));
    }
    return out;
}
namespace {
// Moves uses of stage `from` (body `body`) to stage `to`, for an intent that targets it.
QCborValue chain(const QCborValue &v, const QString &from, const QString &to, const QString &body) {
    if (v.isMap()) {
        auto m = v.toMap();
        if (bodyMap(m) && m.value("source").toMap().value("object").toString() == from &&
            m.value("body").toString() == body) {
            auto source = m.value("source").toMap();
            source.insert(QStringLiteral("object"), to);
            m.insert(QStringLiteral("source"), source);
            return m;
        }
        if (referenceMap(m) && m.value("object").toString() == from &&
            m.value("role").toString() != "Object") {
            m.insert(QStringLiteral("object"), to);
            return m;
        }
        QCborMap out;
        for (auto it = m.cbegin(); it != m.cend(); ++it)
            out.insert(it.key(), chain(it.value(), from, to, body));
        return out;
    }
    if (v.isArray()) {
        QCborArray a;
        for (auto item : v.toArray())
            a.append(chain(item, from, to, body));
        return a;
    }
    return v;
}
} // namespace
QCborArray insertIntent(const QCborArray &intents, const QCborMap &intent) {
    auto added = read(intent);
    qsizetype at = intents.size();
    for (qsizetype i = 0; i < intents.size(); ++i)
        if (intents[i].toMap().value("rolled_back").toBool()) {
            at = i;
            break;
        }
    QCborArray out;
    for (qsizetype i = 0; i < at; ++i)
        out.append(intents[i]);
    out.append(added.map);
    auto body = added.map.value("target").toMap().value("body").toString();
    for (qsizetype i = at; i < intents.size(); ++i) {
        auto later = intents[i].toMap();
        auto target = later.value("target");
        bool sameStage = !added.targetSource.isEmpty() && target.isMap() &&
                         bodyMap(target.toMap()) &&
                         target.toMap().value("source").toMap().value("object").toString() ==
                             added.targetSource &&
                         target.toMap().value("body").toString() == body;
        if (sameStage)
            later = read(chain(later, added.targetSource, added.id, body).toMap()).map;
        out.append(later);
    }
    return out;
}
QString rollbackPosition(const QCborArray &intents) {
    for (auto v : intents)
        if (v.toMap().value("rolled_back").toBool())
            return v.toMap().value("id").toString();
    return {};
}
QStringList absorbedSketches(const QCborArray &before, const QCborArray &after,
                             const QStringList &sketchIds) {
    auto used = [&](const QCborArray &intents) {
        QSet<QString> out;
        for (auto v : intents)
            for (auto &r : ModelingIntent::parse(v.toMap()).graphNode().references)
                if (sketchIds.contains(r.object))
                    out.insert(r.object);
        return out;
    };
    auto remaining = used(after);
    QStringList out;
    for (auto &id : used(before))
        if (!remaining.contains(id))
            out.append(id);
    std::sort(out.begin(), out.end());
    return out;
}
} // namespace cad::features
