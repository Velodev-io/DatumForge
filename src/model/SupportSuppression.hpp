#pragma once
#include "Supports.hpp"
#include <QCborArray>
#include <QCborMap>
namespace cad::model {
// SolidWorks Suppress/Unsuppress across a Part's supports and modeling intents (SP-Q).
//
// Parent/child follows the stored definitions. A sketch, 3D sketch, curve or datum is a
// parent of everything that references it: sketches attached to a datum, features using a
// profile sketch, curves built from a sketch, datums placed on a curve. A modeling feature is
// a parent of the supports that use its result, and SolidWorks suppresses those with it.
// Between modeling features, features::suppressIntents / unsuppressIntents decide
// (provenance aware: a suppressed modifying feature passes its body through).
//
// Semantic only: the worker still rebuilds the part and refuses the edit if anything fails,
// for example a legacy history feature that uses a suppressed sketch.
struct PartSuppression {
    SupportDefinition supports;
    QCborArray intents;
    QStringList added; // Supports and features changed along with the requested ones.
};
// `ids` are FeatureManager node ids: a sketch, 3D sketch, curve, datum output (standing for
// its datum) or modeling intent. Suppresses them and everything that depends on them.
PartSuppression suppressPart(const QCborMap &document, const QStringList &ids);
// Unsuppresses `ids` and the suppressed parents they need; with `dependents`, also the
// suppressed children that use them (SolidWorks "Unsuppress with Dependents").
PartSuppression unsuppressPart(const QCborMap &document, const QStringList &ids,
                               bool dependents = false);
} // namespace cad::model
