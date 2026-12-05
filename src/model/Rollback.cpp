#include "Rollback.hpp"
#include "History.hpp"
#include "SupportEditing.hpp"
#include "features/IntentEdits.hpp"
#include <QSet>
#include <algorithm>
namespace cad::model {
using domain::check;
namespace {
// The part rolled to the end, with its tree rows.
struct Unrolled {
    PartRollback part;
    std::vector<HistoryItem> rows;
};
Unrolled unroll(const QCborMap &document) {
    Unrolled u;
    u.part.supports = editableSupports(document);
    u.part.supports.rolled_back.clear();
    auto modeling = document.value("modeling").toMap();
    u.part.intents = features::rollIntents(modeling.value("intents").toArray(), {});
    auto d = document;
    d.insert(QStringLiteral("model_supports"), u.part.supports.map());
    if (document.contains(QStringLiteral("modeling"))) {
        modeling.insert(QStringLiteral("intents"), u.part.intents);
        d.insert(QStringLiteral("modeling"), modeling);
    }
    u.rows = partHistory(d);
    return u;
}
bool contains(const HistoryItem &row, const QString &id) {
    if (row.id == id)
        return true;
    return std::any_of(row.children.begin(), row.children.end(),
                       [&](const HistoryItem &child) { return contains(child, id); });
}
void units(const SupportDefinition &supports, const HistoryItem &row, QStringList &out) {
    if (row.role != "Intent" && row.role != "Feature")
        if (auto unit = supports.suppressionUnit(row.id); !unit.isEmpty() && !out.contains(unit))
            out.append(unit);
    for (auto &child : row.children)
        units(supports, child, out);
}
} // namespace
QStringList rollbackRows(const QCborMap &document) {
    QStringList out;
    for (auto &row : unroll(document).rows)
        out.append(row.id);
    return out;
}
QString rollbackPosition(const QCborMap &document) {
    for (auto &row : partHistory(document))
        if (row.rolledBack)
            return row.id;
    return {};
}
PartRollback rollPart(const QCborMap &document, const QString &first) {
    auto u = unroll(document);
    auto &part = u.part;
    if (first.isEmpty()) {
        part.supports.map();
        return part;
    }
    qsizetype start = -1;
    for (qsizetype i = 0; i < qsizetype(u.rows.size()) && start < 0; ++i)
        if (contains(u.rows[size_t(i)], first))
            start = i;
    check(start >= 0, "ReferenceMissing", "Choose a row of this part's FeatureManager");
    // A datum's outputs roll back together: start at the first row of any support that rolls.
    QStringList rolled;
    for (bool moved = true; moved;) {
        moved = false;
        rolled.clear();
        for (auto i = start; i < qsizetype(u.rows.size()); ++i)
            units(part.supports, u.rows[size_t(i)], rolled);
        for (qsizetype i = 0; i < start && !moved; ++i) {
            QStringList earlier;
            units(part.supports, u.rows[size_t(i)], earlier);
            if (std::any_of(earlier.begin(), earlier.end(),
                            [&](const QString &unit) { return rolled.contains(unit); })) {
                start = i;
                moved = true;
            }
        }
    }
    QString firstIntent;
    for (auto i = start; i < qsizetype(u.rows.size()); ++i) {
        const auto &row = u.rows[size_t(i)];
        check(row.role != "Feature", "UnsupportedOperation",
              "History features cannot be rolled back; roll back above the modeling features "
              "only");
        if (row.role == "Intent" && firstIntent.isEmpty())
            firstIntent = row.id;
    }
    if (!firstIntent.isEmpty())
        part.intents = features::rollIntents(part.intents, firstIntent);
    part.supports.rolled_back = rolled;
    part.supports.map();
    return part;
}
} // namespace cad::model
