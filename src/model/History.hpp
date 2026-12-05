#pragma once
#include <QCborMap>
#include <QString>
#include <vector>
namespace cad::model {
// One row of the SolidWorks-style FeatureManager history for a Part.
// The projection is display-only: it never changes stored definitions.
struct HistoryItem {
    QString id;   // Stable node identity (feature, intent, sketch, datum output or curve)
    QString role; // Sketch, SpatialSketch, Feature, Intent, DatumPlane, DatumAxis, DerivedCurve
    QString type; // Feature/curve kind such as Extrude, Fillet or HelixSpiral
    QString name; // FeatureManager label
    bool suppressed = false;
    bool rolledBack = false;           // Below the SolidWorks rollback bar (modeling intents)
    std::vector<HistoryItem> children; // Profile sketches absorbed by their first consuming feature
    QString operation;                 // NewBody, Add or Cut for solid features; empty otherwise
};
// Orders every Part history node exactly as the model rebuilds it: legacy features,
// modeling intents, datums, planar/3D sketches and derived curves share one list.
// Sketches consumed by a solid feature are nested under the first consumer.
// Malformed or partial records degrade to stored order instead of throwing.
std::vector<HistoryItem> partHistory(const QCborMap &documentRecord);
// SolidWorks default label for a feature kind, e.g. Extrude/NewBody -> Boss-Extrude.
QString defaultFeatureLabel(const QString &kind, const QString &operation);
// Next free SolidWorks-style name for a new history node, e.g. Boss-Extrude3.
QString nextFeatureName(const QCborMap &documentRecord, const QString &kind,
                        const QString &operation = {});
} // namespace cad::model
