#pragma once
#include "Supports.hpp"
#include <QCborArray>
#include <QCborMap>
namespace cad::model {
// SolidWorks rollback bar over a Part's whole FeatureManager history (SP-K, SP-R).
//
// The bar sits above one top-level row. That row and every row after it, with the sketches
// nested under them, are rolled back: modeling intents through `rolled_back: true`, and
// sketches, 3D sketches, curves and datums through the support model's `rolled_back` list.
// Rows follow model::partHistory, which is a rebuild order, so nothing above the bar uses a
// rolled-back row. History (Module 5) features cannot be rolled back.
struct PartRollback {
    SupportDefinition supports;
    QCborArray intents;
};
// The top-level rows the bar can sit above, in rebuild order with nothing rolled back.
QStringList rollbackRows(const QCborMap &document);
// The first rolled-back top-level row, or empty when the bar is at the end.
QString rollbackPosition(const QCborMap &document);
// Rolls back the top-level row `first` (or the row a nested sketch `first` is under) and
// everything after it; empty rolls to the end.
PartRollback rollPart(const QCborMap &document, const QString &first);
} // namespace cad::model
