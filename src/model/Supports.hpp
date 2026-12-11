#pragma once
#include "domain/GeometryReference.hpp"
#include "evaluation/Graph.hpp"
#include "sketch/Sketch.hpp"
namespace cad::model {
// Versioned semantic definitions shared by previews and durable CM4.c collections.
struct Datum {
    QString id = newId(), kind = "DatumPlane", mode = "Offset";
    std::vector<domain::GeometryReference> references;
    QCborMap parameters;
    bool reversed = false;
    void validate() const;
    QStringList outputs() const;
    QCborMap map() const;
    static Datum parse(const QCborMap &map);
};
struct Attachment {
    QString sketch;
    domain::GeometryReference reference;
    double offset = 0, angle = 0;
    bool reversed = false;
    QCborMap map() const;
    static Attachment parse(const QCborMap &map);
};
struct Conversion {
    QString id = newId(), sketch;
    std::vector<domain::GeometryReference> sources;
    QMap<QString, QString>
        members; // Generated identities/roles, checked against recomputed output.
    double angle = 0, scale = 1;
    sketch::Vec2 center, translation;
    bool construction = false;
    // Version 2. `slotIdentity`: the members of an edge, curve, vertex or point source are named
    // by the source's slot, not by its geometry, so they keep their identities when the
    // source is repaired. `copies`: the target sketch keeps a copy of each declared member
    // so that drawn geometry can be related to it; the rebuild replaces the copies.
    bool slotIdentity = false, copies = false;
    // Version 3. `analytic`: a circular source whose axis is parallel to the target normal
    // becomes a Circle or Arc, with a Fixed centre and generated Diameter (circle) or
    // Radius, StartAngle and Sweep (arc) dimensions, instead of a spline.
    bool analytic = false;
    // Version 4. `conics` (with `analytic`): also a circle in any other plane, and an
    // ellipse, become an Ellipse or EllipticalArc with a Fixed centre and focus and
    // generated MinorRadius (and StartAngle and Sweep) dimensions, unless the projection is
    // edge-on or a circle.
    bool conics = false;
    // Version 5. `datumLines` (with `conics`): a datum plane seen edge-on and a datum axis
    // not normal to the target project as a Line with two Fixed points, so a plane or an
    // axis can act as a line in a relation. The segment is 100 mm long, centred on the
    // point of the trace nearest the target origin.
    bool datumLines = false;
    int version() const {
        return datumLines ? 5 : conics ? 4 : analytic ? 3 : slotIdentity || copies ? 2 : 1;
    }
    QCborMap map() const;
    static Conversion parse(const QCborMap &map);
};
struct SupportDefinition {
    QString document = "Self";
    QCborArray sketches, features;
    std::vector<Datum> datums;
    std::vector<Attachment> attachments;
    std::vector<Conversion> conversions;
    QCborArray spatial_sketches, derived_curves;
    QCborArray appearance_overrides, section_views, materials;
    QCborMap material;
    QStringList history;
    // SolidWorks Suppress for supports (SP-Q): ids of suppressed sketches, 3D sketches,
    // derived curves and datum definitions. They are not rebuilt; a suppressed sketch's
    // Convert Entities and every output of a suppressed datum are skipped with it.
    QStringList suppressed;
    // SolidWorks rollback bar for supports (SP-R): ids, as for `suppressed`, of the supports
    // below the bar. They are not rebuilt either.
    QStringList rolled_back;
    // The suppressible support a graph node belongs to: the sketch, 3D sketch, derived
    // curve or datum definition itself, a conversion's sketch or a datum output's
    // definition. Empty for legacy features and unknown ids.
    QString suppressionUnit(const QString &node) const;
    bool nodeSuppressed(const QString &node) const {
        auto unit = suppressionUnit(node);
        return !unit.isEmpty() && suppressed.contains(unit);
    }
    bool nodeRolledBack(const QString &node) const {
        auto unit = suppressionUnit(node);
        return !unit.isEmpty() && rolled_back.contains(unit);
    }
    std::vector<evaluation::GraphNode> nodes() const;
    evaluation::Graph graph(bool validateHistory = true) const;
    void sequence();
    QCborMap map() const;
    static SupportDefinition parse(const QCborMap &map);
};
} // namespace cad::model
