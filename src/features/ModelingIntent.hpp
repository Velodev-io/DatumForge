#pragma once
#include "evaluation/Graph.hpp"
namespace cad::features {
// CM5 semantic contract only. Not an accepted Feature or a geometry adapter.
class ModelingIntent {
    QCborMap definition;
    evaluation::GraphNode node;
    QMap<QString, QString> sourceKinds;
    ModelingIntent() = default;
    static ModelingIntent parseVersion1(const QCborMap &map);
    static QCborMap compose(const QCborMap &intent, bool suppressed, bool rolledBack,
                            const QString &name);

  public:
    // Version 1 intents are active and unnamed. Version 2 adds feature state to the same
    // definition: `suppressed: true` (SolidWorks Suppress; rebuild skips it, a modified body
    // passes through), `rolled_back: true` (below the rollback bar; not rebuilt at all)
    // and/or `name` (the stored FeatureManager name; unnamed intents are numbered in tree
    // order).
    static ModelingIntent parse(const QCborMap &map);
    // Returns `intent` (any version) with its suppression state set, re-validated.
    static QCborMap withSuppression(const QCborMap &intent, bool suppressed);
    // Returns `intent` with its rollback state set, re-validated.
    static QCborMap withRollback(const QCborMap &intent, bool rolledBack);
    static QCborMap withState(const QCborMap &intent, bool suppressed, bool rolledBack);
    // Returns `intent` with its stored name set; an empty name removes it.
    static QCborMap withName(const QCborMap &intent, const QString &name);
    QCborMap map() const {
        return definition;
    }
    bool suppressed() const {
        return definition.value("suppressed").toBool();
    }
    bool rolledBack() const {
        return definition.value("rolled_back").toBool();
    }
    QString name() const {
        return definition.value("name").toString();
    }
    evaluation::GraphNode graphNode() const {
        return node;
    }
    evaluation::Graph graph(const std::vector<evaluation::GraphNode> &upstream, QStringList history,
                            QString document = "Self") const;
};
} // namespace cad::features
