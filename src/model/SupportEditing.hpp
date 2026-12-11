#pragma once
#include "Supports.hpp"
namespace cad::model {
SupportDefinition editableSupports(const QCborMap &document);
SupportDefinition editSupportedFeatures(const QCborMap &document, QCborArray features);
SupportDefinition editSupportedSketches(const QCborMap &document, QCborArray sketches);
SupportDefinition editSupportedSpatialSketches(const QCborMap &document,
                                               QCborArray spatialSketches);
SupportDefinition editSupportedDerivedCurves(const QCborMap &document, QCborArray derivedCurves);
bool convertedSketch(const QCborMap &document, QString sketch);
// The read-only members Convert Entities generates in a sketch: those its conversions
// declare, and those the accepted sketch has beyond the stored definition.
QSet<QString> convertedMembers(const QCborMap &document, QString sketch);
// A Fixed relation or circle, arc or ellipse dimension Convert Entities generated for one of the
// `generated` members; it is read-only with its member.
bool generatedConstraint(const sketch::Constraint &c, const QSet<QString> &generated);
} // namespace cad::model
