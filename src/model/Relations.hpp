#pragma once
#include <QCborMap>
#include <QStringList>
namespace cad::model {
// SolidWorks Parent/Child Relationships for one FeatureManager node of a Part (a history
// item id from partHistory, or a principal plane as "principal/XY"). Display-only: it
// reads the stored definitions and the accepted modeling provenance.
//
// A node's parents are what it is built on:
// - the sketches, datums, curves and legacy features it references;
// - for faces, edges and vertices of a modeling stage, the feature that generated or last
//   modified that topology (from provenance; the named stage when there is none);
// - for a whole body, the feature that created the body (a modifying feature passes its
//   body through, as Suppress does);
// - for a sketch without a support, the principal plane it lies on.
// Children are the nodes that have it as a parent. Both lists are in history order.
struct Relations {
    QStringList parents, children;
};
Relations parentChild(const QCborMap &documentRecord, const QString &id);
} // namespace cad::model
