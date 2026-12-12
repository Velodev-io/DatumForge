#pragma once
#include <Geom_BSplineCurve.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>
#include <vector>

// Loft skinning for the options OCCT's through-sections loft does not offer: explicit end
// tangency, several connectors and guide curves. The surface interpolates the section curves
// (made compatible exactly as BRepOffsetAPI_ThruSections does, through GeomFill_Profiler, which
// approximates conics to Precision::Confusion()), so every section lies on the result.
namespace cad::geometry::modeling::skin {

// Ordered, oriented edges of a wire.
std::vector<TopoDS_Edge> edges(const TopoDS_Wire &wire);

// Fraction of the perimeter (0 <= f < 1) from the wire start to the point nearest `point`.
// Throws InvalidGeometry if the point is farther than `tolerance` from the wire.
double fraction(const TopoDS_Wire &wire, const gp_Pnt &point, double tolerance);

// The closed wire rebuilt to start at fractions[0] and with a vertex at every other fraction.
TopoDS_Wire split(const TopoDS_Wire &wire, const std::vector<double> &fractions);

// Closed wires already split by `split` with the same connector fractions (per section, the
// first fraction is the start) gain vertices so that every span between consecutive connector
// vertices has the same edge count on every section. A span is subdivided at the arc-length
// midpoint of its longest edge.
std::vector<TopoDS_Wire> equalize(const std::vector<TopoDS_Wire> &wires,
                                  const std::vector<std::vector<double>> &fractions);

// A connected chain of curves (a guide) as one non-rational B-spline in wire order.
Handle(Geom_BSplineCurve) chain(const TopoDS_Wire &wire);

// Sense of traversal: the area normal of a closed wire (Newell's method on samples).
gp_Vec traversalNormal(const TopoDS_Wire &wire);

struct End {
    bool active = false;
    gp_Vec tangent; // dS/dv for the loft parameter v normalized to [0, 1]
};

struct Guide {
    Handle(Geom_BSplineCurve) curve; // non-rational
    int vertex = 0;                  // index of the section vertex the guide passes through
    std::vector<double> parameters;  // curve parameter at every section, strictly monotonic
};

// Skins compatible wires (equal edge counts, corresponding vertices). Solid output caps the
// first and last sections and needs closed planar sections.
TopoDS_Shape skin(const std::vector<TopoDS_Wire> &wires, const End &start, const End &end,
                  const std::vector<Guide> &guides, bool solid);

// The chord-length loft parameters of the section centroids, normalized to [0, 1].
std::vector<double> parameters(const std::vector<TopoDS_Wire> &wires);

} // namespace cad::geometry::modeling::skin
