#pragma once
#include <QString>
#include <TopAbs_ShapeEnum.hxx>
#include <TopoDS_Shape.hxx>
namespace cad::geometry {
// Re-identifies one face, edge or vertex of a feature's former result in its current
// result, after an upstream edit has changed its geometry and so its token.
//
// The two results must have the same topology: the same numbers of faces, edges and
// vertices and the same labelled incidence structure. Faces are labelled by surface type
// and, for planes, cylinders and cones, by direction; edges by curve type and, for lines,
// by direction. The labels are refined jointly over both incidence graphs until stable.
// The shape follows only when its refined label occurs exactly once in each result and
// both results have the same label counts. If directions change (for example a draft
// angle edit), one retry uses the type labels alone. Anything else, including a symmetry
// that leaves two shapes alike, returns an empty token: nothing is guessed.
QString followTopology(const TopoDS_Shape &former, const TopoDS_Shape &current,
                       TopAbs_ShapeEnum kind, const QString &token);
} // namespace cad::geometry
