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
    // Version 1 intents are active. Version 2 is a suppressed intent: the same definition
    // plus `suppressed: true` (SolidWorks Suppress). Rebuild skips it; it stays in history.
    static ModelingIntent parse(const QCborMap &map);
    // Returns `intent` (any version) with its suppression state set, re-validated.
    static QCborMap withSuppression(const QCborMap &intent, bool suppressed);
    QCborMap map() const {
        return definition;
    }
    bool suppressed() const {
        return definition.value("suppressed").toBool();
    }
    evaluation::GraphNode graphNode() const {
        return node;
    }
    evaluation::Graph graph(const std::vector<evaluation::GraphNode> &upstream, QStringList history,
                            QString document = "Self") const;
};
} // namespace cad::features
