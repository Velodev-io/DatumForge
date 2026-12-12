#include "Treatments.hpp"
#include "SupportReferences.hpp"
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Check.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <TColgp_Array1OfPnt2d.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <array>
#include <gp_Pln.hxx>

namespace cad::geometry::modeling {
using domain::check;
constexpr double mm = 1000.0;

namespace {
TopoDS_Edge resolveEdge(const TopoDS_Shape &target, const domain::GeometryReference &ref,
                        const Context &context) {
    if (!ref.topology.isEmpty()) {
        for (TopExp_Explorer ex(target, TopAbs_EDGE); ex.More(); ex.Next()) {
            if (supportToken(ex.Current()) == ref.topology)
                return TopoDS::Edge(ex.Current());
        }
    }
    auto shape = context.references.topology(ref);
    check(!shape.IsNull() && shape.ShapeType() == TopAbs_EDGE, "ReferenceMissing",
          "Selected edge is missing or invalid");
    return TopoDS::Edge(shape);
}

TopoDS_Face resolveFace(const TopoDS_Shape &target, const domain::GeometryReference &ref,
                        const Context &context) {
    auto shape = context.references.topology(ref);
    check(!shape.IsNull() && shape.ShapeType() == TopAbs_FACE, "ReferenceMissing",
          "Selected face is missing");
    for (TopExp_Explorer face(target, TopAbs_FACE); face.More(); face.Next())
        if (face.Current().IsSame(shape) || supportToken(face.Current()) == ref.topology)
            return TopoDS::Face(face.Current());
    throw domain::Error("ReferenceMissing", "Reference face is not in the target body");
}

TopoDS_Face faceForEdge(const TopoDS_Shape &target, const TopoDS_Edge &edge) {
    TopTools_IndexedDataMapOfShapeListOfShape edgeFaceMap;
    TopExp::MapShapesAndAncestors(target, TopAbs_EDGE, TopAbs_FACE, edgeFaceMap);
    if (edgeFaceMap.Contains(edge)) {
        const auto &faces = edgeFaceMap.FindFromKey(edge);
        if (!faces.IsEmpty())
            return TopoDS::Face(faces.First());
    }
    throw domain::Error("ReferenceMissing", "Reference face for edge not found");
}

TopoDS_Face otherFaceForEdge(const TopoDS_Shape &target, const TopoDS_Edge &edge,
                             const TopoDS_Face &face) {
    TopTools_IndexedDataMapOfShapeListOfShape edgeFaceMap;
    TopExp::MapShapesAndAncestors(target, TopAbs_EDGE, TopAbs_FACE, edgeFaceMap);
    if (edgeFaceMap.Contains(edge)) {
        const auto &faces = edgeFaceMap.FindFromKey(edge);
        bool adjacent = false;
        for (auto it = faces.cbegin(); it != faces.cend(); ++it)
            adjacent = adjacent || it->IsSame(face);
        check(adjacent, "InvalidInput", "Chamfer reference face does not adjoin the edge");
        for (auto it = faces.cbegin(); it != faces.cend(); ++it)
            if (!it->IsSame(face))
                return TopoDS::Face(*it);
    }
    throw domain::Error("InvalidInput", "Chamfer reference face does not adjoin the edge");
}

gp_Vec inward(const TopoDS_Face &face) {
    gp_Vec n(BRepAdaptor_Surface(face).Plane().Axis().Direction());
    if (face.Orientation() == TopAbs_REVERSED)
        n.Reverse();
    return -n; // a solid's face normal points out of the material
}

// Centre and radius of the circle tangent to three planes in the cross-section d.x = at.
std::pair<gp_Pnt, double> tangentCircle(const std::array<TopoDS_Face, 3> &faces, gp_Dir d,
                                        double at) {
    double a[4][5];
    for (int row = 0; row < 3; ++row) {
        auto n = inward(faces[size_t(row)]);
        check(std::abs(n.Dot(gp_Vec(d))) < 1e-9, "UnsupportedOperation",
              "Full round needs side and center faces along the edges (a prismatic rib)");
        a[row][0] = n.X();
        a[row][1] = n.Y();
        a[row][2] = n.Z();
        a[row][3] = -1;
        a[row][4] = n.Dot(gp_Vec(BRepAdaptor_Surface(faces[size_t(row)]).Plane().Location().XYZ()));
    }
    a[3][0] = d.X();
    a[3][1] = d.Y();
    a[3][2] = d.Z();
    a[3][3] = 0;
    a[3][4] = at;
    for (int c = 0; c < 4; ++c) {
        int pivot = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::abs(a[r][c]) > std::abs(a[pivot][c]))
                pivot = r;
        check(std::abs(a[pivot][c]) > 1e-12, "InvalidGeometry",
              "No round touches the side and center faces");
        for (int k = 0; k < 5; ++k)
            std::swap(a[c][k], a[pivot][k]);
        for (int r = 0; r < 4; ++r)
            if (r != c) {
                const double f = a[r][c] / a[c][c];
                for (int k = 0; k < 5; ++k)
                    a[r][k] -= f * a[c][k];
            }
    }
    return {gp_Pnt(a[0][4] / a[0][0], a[1][4] / a[1][1], a[2][4] / a[2][2]), a[3][4] / a[3][3]};
}

// CM-184 full round for a prismatic rib (verified by cm6.blend_experiment): the circle tangent
// to both side planes and the center plane bounds two corner regions, removed by one Cut over
// the rib length. OCCT's edge fillet refuses the exact half-width radius, so it is not used.
TopoDS_Shape fullRound(const TopoDS_Shape &target, const TopoDS_Face &side1,
                       const TopoDS_Face &center, const TopoDS_Face &side2, kernel::Part &part,
                       QString owner) {
    for (const auto &face : {side1, center, side2})
        check(BRepAdaptor_Surface(face).GetType() == GeomAbs_Plane, "UnsupportedOperation",
              "Full round on curved faces needs a face-set rolling-ball blend, which OCCT 7.9 "
              "lacks (R1); side and center faces must be planar");
    TopTools_IndexedDataMapOfShapeListOfShape ancestors;
    TopExp::MapShapesAndAncestors(target, TopAbs_EDGE, TopAbs_FACE, ancestors);
    TopTools_IndexedMapOfShape centerEdges;
    TopExp::MapShapes(center, TopAbs_EDGE, centerEdges);
    std::vector<TopoDS_Edge> first, second;
    for (int i = 1; i <= centerEdges.Extent(); ++i) {
        const auto &edge = TopoDS::Edge(centerEdges(i));
        if (!ancestors.Contains(edge))
            continue;
        for (const auto &face : ancestors.FindFromKey(edge)) {
            if (face.IsSame(side1))
                first.push_back(edge);
            if (face.IsSame(side2))
                second.push_back(edge);
        }
    }
    check(first.size() == 1 && second.size() == 1, "InvalidGeometry",
          "Each full-round side face must share one edge with the center face");
    BRepAdaptor_Curve c1(first[0]), c2(second[0]);
    check(c1.GetType() == GeomAbs_Line && c2.GetType() == GeomAbs_Line &&
              c1.Line().Direction().IsParallel(c2.Line().Direction(), 1e-9),
          "UnsupportedOperation",
          "Full round needs parallel straight center edges (a prismatic rib); a varying width "
          "needs a face-set rolling-ball blend, which OCCT 7.9 lacks (R1)");
    const gp_Dir d = c1.Line().Direction();
    auto span = [&](BRepAdaptor_Curve &c) {
        const double a = gp_Vec(d).Dot(gp_Vec(c.Value(c.FirstParameter()).XYZ())),
                     b = gp_Vec(d).Dot(gp_Vec(c.Value(c.LastParameter()).XYZ()));
        return std::pair{std::min(a, b), std::max(a, b)};
    };
    auto [s0, s1] = span(c1);
    auto [u0, u1] = span(c2);
    check(std::abs(s0 - u0) <= 1e-7 && std::abs(s1 - u1) <= 1e-7, "UnsupportedOperation",
          "Full round needs the center face to end square to its edges");
    // The faces closing the center face at its ends must be planes square to the edges, so
    // that the corner prisms over the edge span remove all the corner material.
    for (int i = 1; i <= centerEdges.Extent(); ++i) {
        const auto &edge = centerEdges(i);
        if (edge.IsSame(first[0]) || edge.IsSame(second[0]) || !ancestors.Contains(edge))
            continue;
        for (const auto &face : ancestors.FindFromKey(edge)) {
            if (face.IsSame(center))
                continue;
            BRepAdaptor_Surface end(TopoDS::Face(face));
            check(end.GetType() == GeomAbs_Plane &&
                      end.Plane().Axis().Direction().IsParallel(d, 1e-9),
                  "UnsupportedOperation",
                  "Full round needs the rib to end at faces square to its edges");
        }
    }
    auto [centre, radius] = tangentCircle({side1, center, side2}, d, s0);
    check(radius > 1e-7, "InvalidGeometry", "The side and center faces enclose no round");
    const gp_Pnt touch = centre.Translated(-inward(center) * radius);
    const gp_Pnt touchMid = touch.Translated(gp_Vec(d) * ((s1 - s0) / 2));
    BRepClass_FaceClassifier inside(center, touchMid, 1e-7);
    check(inside.State() == TopAbs_IN, "InvalidGeometry",
          "The round would not meet the center face between its edges");
    auto onSection = [&](gp_Pnt p) {
        return p.Translated(gp_Vec(d) * (s0 - gp_Vec(d).Dot(gp_Vec(p.XYZ()))));
    };
    const gp_Vec length = gp_Vec(d) * (s1 - s0);
    auto corner = [&](const TopoDS_Face &side, gp_Pnt cornerPoint) {
        const gp_Pnt tangent = centre.Translated(-inward(side) * radius);
        const gp_Vec mid =
            (gp_Vec(centre, tangent).Normalized() + gp_Vec(centre, touch).Normalized())
                .Normalized() *
            radius;
        Handle(Geom_TrimmedCurve) arc =
            GC_MakeArcOfCircle(touch, centre.Translated(mid), tangent).Value();
        BRepBuilderAPI_MakeWire wire(BRepBuilderAPI_MakeEdge(tangent, cornerPoint).Edge(),
                                     BRepBuilderAPI_MakeEdge(cornerPoint, touch).Edge(),
                                     BRepBuilderAPI_MakeEdge(arc).Edge());
        check(wire.IsDone(), "InvalidGeometry", "Full-round corner region failed");
        return BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(wire.Wire(), true).Face(), length)
            .Shape();
    };
    TopTools_ListOfShape arguments, tools;
    arguments.Append(target);
    tools.Append(corner(side1, onSection(c1.Value(c1.FirstParameter()))));
    tools.Append(corner(side2, onSection(c2.Value(c2.FirstParameter()))));
    BRepAlgoAPI_Cut cut;
    cut.SetArguments(arguments);
    cut.SetTools(tools);
    cut.Build();
    check(cut.IsDone() && !cut.HasErrors() && BRepAlgoAPI_Check(cut.Shape()).IsValid(),
          "InvalidGeometry", "Full round failed");
    kernel::recordShapeHistory(part, owner, cut, target);
    return cut.Shape();
}

std::vector<TopoDS_Face> faces(const TopoDS_Shape &target, const QCborArray &refs,
                               const Context &context) {
    std::vector<TopoDS_Face> result;
    for (auto value : refs)
        result.push_back(
            resolveFace(target, domain::GeometryReference::parse(value.toMap()), context));
    return result;
}
} // namespace

TopoDS_Shape fillet(const TopoDS_Shape &target, const QCborMap &intent, const Context &context,
                    kernel::Part &part, QString owner) {
    auto method = intent.value("method").toString();
    check(intent.value("propagate_tangent").toBool(), "UnsupportedOperation",
          "Disabling tangent propagation is not supported by this OCCT adapter");

    if (method == "FullRound") {
        auto s1 = faces(target, intent.value("side_faces1").toArray(), context);
        auto c = faces(target, intent.value("center_faces").toArray(), context);
        auto s2 = faces(target, intent.value("side_faces2").toArray(), context);
        check(s1.size() == 1 && c.size() == 1 && s2.size() == 1, "UnsupportedOperation",
              "Full round takes one face per set; chains of faces need a face-set rolling-ball "
              "blend, which OCCT 7.9 lacks (R1)");
        return fullRound(target, s1[0], c[0], s2[0], part, owner);
    }

    BRepFilletAPI_MakeFillet builder(target);

    if (method == "Face") {
        // CM-183: a ball of the radius touching both face sets rolls along their common edges,
        // which is the edge fillet of those edges. Sets without a common edge need a face-set
        // blend; OCCT 7.9 fillets take edges of the shape only (cm6.blend_experiment).
        auto set1 = faces(target, intent.value("faces1").toArray(), context);
        auto set2 = faces(target, intent.value("faces2").toArray(), context);
        for (const auto &a : set1)
            for (const auto &b : set2)
                check(!a.IsSame(b), "InvalidInput", "A face cannot be in both face fillet sets");
        TopTools_IndexedMapOfShape common;
        for (const auto &a : set1) {
            TopTools_IndexedMapOfShape edges;
            TopExp::MapShapes(a, TopAbs_EDGE, edges);
            for (const auto &b : set2)
                for (TopExp_Explorer e(b, TopAbs_EDGE); e.More(); e.Next())
                    if (edges.Contains(e.Current()))
                        common.Add(e.Current());
        }
        check(common.Extent() > 0, "UnsupportedOperation",
              "Face sets without a common edge need a face-set rolling-ball blend, which OCCT "
              "7.9 lacks (R1)");
        const double r = intent.value("radius").toDouble() * mm;
        for (int i = 1; i <= common.Extent(); ++i)
            builder.Add(r, TopoDS::Edge(common(i)));
    } else if (method == "Constant") {
        double r = intent.value("radius").toDouble() * mm;
        for (auto val : intent.value("edges").toArray()) {
            auto edge = resolveEdge(target, domain::GeometryReference::parse(val.toMap()), context);
            builder.Add(r, edge);
        }
    } else if (method == "MultipleRadius") {
        for (auto val : intent.value("radii").toArray()) {
            auto m = val.toMap();
            double r = m.value("radius").toDouble() * mm;
            auto edge = resolveEdge(
                target, domain::GeometryReference::parse(m.value("edge").toMap()), context);
            builder.Add(r, edge);
        }
    } else if (method == "Variable") {
        auto edge = resolveEdge(
            target, domain::GeometryReference::parse(intent.value("edge").toMap()), context);
        auto pts = intent.value("control_points").toArray();
        TColgp_Array1OfPnt2d arr(1, int(pts.size()));
        for (int i = 0; i < pts.size(); ++i) {
            auto pt = pts[i].toMap();
            arr.SetValue(i + 1, gp_Pnt2d(pt.value("parameter").toDouble(),
                                         pt.value("radius").toDouble() * mm));
        }
        if (intent.value("transition") == "Linear") {
            check(pts.size() == 2, "UnsupportedOperation",
                  "Linear radius transition currently requires two endpoints");
            builder.Add(arr.Value(1).Y(), arr.Value(2).Y(), edge);
        } else {
            builder.Add(arr, edge);
        }
    } else {
        throw domain::Error("UnsupportedOperation", "Unsupported fillet method: " + method);
    }

    builder.Build();
    check(builder.IsDone() && BRepAlgoAPI_Check(builder.Shape()).IsValid(), "InvalidGeometry",
          "Fillet failed; reduce radius or choose supported edges");
    kernel::recordShapeHistory(part, owner, builder, target);
    return builder.Shape();
}

TopoDS_Shape chamfer(const TopoDS_Shape &target, const QCborMap &intent, const Context &context,
                     kernel::Part &part, QString owner) {
    auto method = intent.value("method").toString();
    check(intent.value("propagate_tangent").toBool(), "UnsupportedOperation",
          "Disabling tangent propagation is not supported by this OCCT adapter");
    BRepFilletAPI_MakeChamfer builder(target);

    for (auto val : intent.value("edges").toArray()) {
        auto edge = resolveEdge(target, domain::GeometryReference::parse(val.toMap()), context);
        if (method == "EqualDistance") {
            double d = intent.value("distance").toDouble() * mm;
            builder.Add(d, edge);
        } else if (method == "DistanceDistance") {
            double d1 = intent.value("distance1").toDouble() * mm;
            double d2 = intent.value("distance2").toDouble() * mm;
            bool flip = intent.value("flip").toBool();
            TopoDS_Face face;
            if (intent.contains(QStringLiteral("reference_face")) &&
                !intent.value("reference_face").isNull()) {
                face = resolveFace(
                    target,
                    domain::GeometryReference::parse(intent.value("reference_face").toMap()),
                    context);
            } else {
                face = faceForEdge(target, edge);
            }
            otherFaceForEdge(target, edge, face);
            builder.Add(flip ? d2 : d1, flip ? d1 : d2, edge, face);
        } else if (method == "AngleDistance") {
            double d = intent.value("distance").toDouble() * mm;
            double angle = intent.value("angle").toDouble();
            bool flip = intent.value("flip").toBool();
            TopoDS_Face face;
            if (intent.contains(QStringLiteral("reference_face")) &&
                !intent.value("reference_face").isNull()) {
                face = resolveFace(
                    target,
                    domain::GeometryReference::parse(intent.value("reference_face").toMap()),
                    context);
            } else {
                face = faceForEdge(target, edge);
            }
            otherFaceForEdge(target, edge, face);
            if (flip) {
                auto other = otherFaceForEdge(target, edge, face);
                builder.AddDA(d, angle, edge, other);
            } else {
                builder.AddDA(d, angle, edge, face);
            }
        } else {
            throw domain::Error("UnsupportedOperation", "Unsupported chamfer method: " + method);
        }
    }

    builder.Build();
    check(builder.IsDone() && BRepAlgoAPI_Check(builder.Shape()).IsValid(), "InvalidGeometry",
          "Chamfer failed; check dimensions and edges");
    kernel::recordShapeHistory(part, owner, builder, target);
    return builder.Shape();
}

} // namespace cad::geometry::modeling
