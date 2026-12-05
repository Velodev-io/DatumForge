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

  public:
    // Version 1 intents are active. Version 2 adds state flags to the same definition:
    // `suppressed: true` (SolidWorks Suppress; rebuild skips it, a modified body passes
    // through) and/or `rolled_back: true` (below the rollback bar; not rebuilt at all).
    static ModelingIntent parse(const QCborMap &map);
    // Returns `intent` (any version) with its suppression state set, re-validated.
    static QCborMap withSuppression(const QCborMap &intent, bool suppressed);
    // Returns `intent` with its rollback state set, re-validated.
    static QCborMap withRollback(const QCborMap &intent, bool rolledBack);
    static QCborMap withState(const QCborMap &intent, bool suppressed, bool rolledBack);
    QCborMap map() const {
        return definition;
    }
    bool suppressed() const {
        return definition.value("suppressed").toBool();
    }
    bool rolledBack() const {
        return definition.value("rolled_back").toBool();
    }
    evaluation::GraphNode graphNode() const {
        return node;
    }
    evaluation::Graph graph(const std::vector<evaluation::GraphNode> &upstream, QStringList history,
                            QString document = "Self") const;
};
} // namespace cad::features
