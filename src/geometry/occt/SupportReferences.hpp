#pragma once
#include "Part.hpp"
#include "SketchCurve.hpp"
#include "domain/GeometryReference.hpp"
#include "sketch/SpatialSketch.hpp"
#include <functional>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>
#include <memory>
namespace cad::geometry {
// The accepted model's result stages, loaded only when a reference's token is missing
// from the current result. They let a face, edge or vertex reference follow an upstream
// edit that keeps the referenced result's topology (see TopologyFollow.hpp).
class FormerStages {
    std::function<QMap<QString, TopoDS_Shape>()> load;
    mutable std::optional<QMap<QString, TopoDS_Shape>> loaded;

  public:
    explicit FormerStages(std::function<QMap<QString, TopoDS_Shape>()> loader)
        : load(std::move(loader)) {}
    const QMap<QString, TopoDS_Shape> &stages() const;
};
struct SupportAxis {
    sketch::Vec3 origin{0, 0, 0}, direction{0, 0, 1};
};
struct SupportCurve {
    QString key;
    Handle(Geom_Curve) curve;
    double first = 0, last = 1, parameterScale = 1;
    bool edge = false;
    std::optional<gp_Pnt> point;
    QString projectionToken = {};
};
gp_Pnt kernelPoint(sketch::Vec3 point);
sketch::Vec3 siPoint(gp_Pnt point);
gp_Vec vector(sketch::Vec3 value);
sketch::Vec3 coordinates(gp_Vec value);
sketch::Frame supportFrame(gp_Pnt origin, gp_Vec normal, gp_Vec hint = {1, 0, 0});
QString supportToken(const TopoDS_Shape &shape);
class SupportReferences {
    void scope(const domain::GeometryReference &reference) const;

  public:
    QString document = "Self";
    QMap<QString, sketch::Sketch> sketches;
    QMap<QString, sketch::SpatialSketch> spatialSketches;
    QMap<QString, sketch::Frame> planes;
    QMap<QString, SupportAxis> axes;
    QMap<QString, std::vector<SupportCurve>> derived;
    QMap<QString, TopoDS_Shape> stages;
    QCborArray history;
    QMap<QString, qsizetype> stageOrder;
    mutable QCborArray evolution;
    std::shared_ptr<const FormerStages> former;
    QCborMap inspect(const domain::GeometryReference &reference, bool replacements = true) const;
    TopoDS_Shape topology(const domain::GeometryReference &reference) const;
    sketch::Frame plane(const domain::GeometryReference &reference) const;
    SupportAxis axis(const domain::GeometryReference &reference) const;
    SupportCurve curve(const domain::GeometryReference &reference) const;
    double parameter(const domain::GeometryReference &reference) const;
    gp_Pnt point(const domain::GeometryReference &reference) const;
    std::vector<SupportCurve> curves(const domain::GeometryReference &reference) const;
    sketch::Frame tangent(const domain::GeometryReference &reference, double u, double v) const;
    gp_Vec normalAt(const domain::GeometryReference &reference, gp_Pnt point) const;
};
} // namespace cad::geometry
