// Drafted prisms whose sections change shape (CM5.e). See
// docs/decisions/core-modeling-cm5-drafted-sections.md.
//
// A drafted extrusion of a planar profile has, at height z, the mitred offset of the
// profile by z tan(angle): every face moves along its own normal and keeps its sharp
// edges with its neighbours. BRepOffsetAPI_DraftAngle keeps the topology of the prism,
// so it fails once a face vanishes or a hole breaks through the outer wall. This builds
// the same solid with booleans instead:
//  - each profile edge removes (inward) or adds (outward) the material between its
//    straight wall and its drafted face, over the strip perpendicular to the edge;
//  - where two strips leave a gap at a corner, the corner removes or adds the material
//    within both offsets.
// The removed material is never more than the mitred offset removes, because a mitred
// offset removes at least everything within the offset distance of the boundary, and a
// strip only reaches points whose nearest boundary point is on its own edge.
#include "ModelingInternal.hpp"
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRepTools.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <algorithm>
#include <cmath>
#include <gp_Circ.hxx>
#include <numbers>
#include <utility>
#include <vector>
namespace cad::geometry::modeling {
using domain::check;
namespace {
// Tools reach this far (mm) past a wall away from the changing side, so no tool face
// coincides with a prism wall. Profiles never have gaps this narrow.
constexpr double clearance = 1e-3;
using Polygon = std::vector<std::pair<double, double>>; // (s, z): s along the side normal

struct Side {
    TopoDS_Edge edge;
    bool arc = false, towardAxis = false, closed = false;
    gp_Pnt first, last;
    gp_Vec firstTangent, lastTangent; // unit curve derivatives
    gp_Vec firstSide, lastSide;       // unit normals toward the side that changes
    gp_Ax1 axis;                      // arcs: the circle's own axis at its centre
    double radius = 0, span = 0;
};
Side side(const TopoDS_Face &face, const TopoDS_Edge &edge, gp_Dir normal, bool outward) {
    BRepAdaptor_Curve curve(edge);
    check(curve.GetType() == GeomAbs_Line || curve.GetType() == GeomAbs_Circle,
          "UnsupportedOperation", "Draft requires line and arc profile edges");
    Side s;
    s.edge = edge;
    s.arc = curve.GetType() == GeomAbs_Circle;
    double a = curve.FirstParameter(), b = curve.LastParameter();
    gp_Vec d;
    curve.D1(a, s.first, d);
    s.firstTangent = d.Normalized();
    curve.D1(b, s.last, d);
    s.lastTangent = d.Normalized();
    gp_Pnt middle;
    curve.D1((a + b) / 2, middle, d);
    auto left = gp_Vec(normal).Crossed(d).Normalized();
    auto state = [&](double sign) {
        return BRepClass_FaceClassifier(face, middle.Translated(left * (sign * 1e-4)), 1e-7)
            .State();
    };
    auto plus = state(1), minus = state(-1);
    check((plus == TopAbs_IN && minus == TopAbs_OUT) || (plus == TopAbs_OUT && minus == TopAbs_IN),
          "InvalidGeometry", "Profile edge has no unambiguous material side");
    double sign = (plus == TopAbs_IN) != outward ? 1 : -1;
    s.firstSide = gp_Vec(normal).Crossed(s.firstTangent) * sign;
    s.lastSide = gp_Vec(normal).Crossed(s.lastTangent) * sign;
    if (s.arc) {
        auto circle = curve.Circle();
        check(circle.Axis().Direction().IsParallel(normal, 1e-9), "InvalidGeometry",
              "Profile arc is not in the profile plane");
        s.axis = circle.Axis();
        s.radius = circle.Radius();
        s.towardAxis = gp_Vec(middle, circle.Location()).Dot(left * sign) > 0;
        s.span = b - a;
        s.closed = s.first.Distance(s.last) <= 1e-7;
    }
    return s;
}
// The material between the wall (s = 0) and the drafted face (s = z tan angle).
Polygon section(double height, double slope, bool outward) {
    if (outward)
        return {{-clearance, 0}, {-clearance, height}, {height * slope, height}, {0, 0}};
    double top = height + clearance;
    return {{-clearance, -clearance / slope}, {-clearance, top}, {top * slope, top}};
}
// Keeps s <= limit (an arc that shrinks toward its axis cannot pass it).
Polygon clip(const Polygon &polygon, double limit) {
    Polygon result;
    for (size_t i = 0; i < polygon.size(); ++i) {
        auto p = polygon[i], q = polygon[(i + 1) % polygon.size()];
        bool pin = p.first <= limit, qin = q.first <= limit;
        if (pin)
            result.push_back(p);
        if (pin != qin) {
            double f = (limit - p.first) / (q.first - p.first);
            result.push_back({limit, p.second + (q.second - p.second) * f});
        }
    }
    return result;
}
TopoDS_Face face(const std::vector<gp_Pnt> &points) {
    BRepBuilderAPI_MakePolygon polygon;
    for (auto &p : points)
        polygon.Add(p);
    polygon.Close();
    check(polygon.IsDone(), "InvalidGeometry", "Draft section construction failed");
    BRepBuilderAPI_MakeFace make(polygon.Wire(), true);
    check(make.IsDone(), "InvalidGeometry", "Draft section construction failed");
    return make.Face();
}
TopoDS_Face crossSection(const Side &s, const Polygon &polygon, gp_Dir normal) {
    std::vector<gp_Pnt> points;
    if (!s.arc) {
        for (auto [along, up] : polygon)
            points.push_back(s.first.Translated(s.firstSide * along + gp_Vec(normal) * up));
        return face(points);
    }
    auto centre = s.axis.Location();
    auto radial = gp_Vec(centre, s.first).Normalized();
    auto shape = s.towardAxis ? clip(polygon, s.radius) : polygon;
    for (auto [along, up] : shape) {
        double r = s.towardAxis ? s.radius - along : s.radius + along;
        points.push_back(centre.Translated(radial * r + gp_Vec(normal) * up));
    }
    return face(points);
}
TopoDS_Shape revolve(const TopoDS_Face &section, const gp_Ax1 &axis, double angle) {
    BRepPrimAPI_MakeRevol make = angle >= 2 * std::numbers::pi - 1e-12
                                     ? BRepPrimAPI_MakeRevol(section, axis)
                                     : BRepPrimAPI_MakeRevol(section, axis, angle);
    check(make.IsDone(), "InvalidGeometry", "Draft wedge construction failed");
    return make.Shape();
}
TopoDS_Shape sweep(const TopoDS_Shape &section, gp_Vec extent) {
    BRepPrimAPI_MakePrism make(section, extent);
    check(make.IsDone(), "InvalidGeometry", "Draft wedge construction failed");
    return make.Shape();
}
// The material one edge removes or adds, over its own perpendicular strip.
TopoDS_Shape wedge(const Side &s, const Polygon &polygon, gp_Dir normal) {
    auto section = crossSection(s, polygon, normal);
    if (s.arc)
        return revolve(section, s.axis, s.closed ? 2 * std::numbers::pi : s.span);
    return sweep(section, gp_Vec(s.first, s.last));
}
// The same material along the whole carrier line or circle.
TopoDS_Shape carrier(const Side &s, const Polygon &polygon, gp_Dir normal, double reach) {
    auto section = crossSection(s, polygon, normal);
    if (s.arc)
        return revolve(section, s.axis, 2 * std::numbers::pi);
    auto along = gp_Vec(s.first, s.last).Normalized();
    return sweep(moved(section, along * -reach), along * (s.first.Distance(s.last) + 2 * reach));
}
TopoDS_Shape common(const TopoDS_Shape &a, const TopoDS_Shape &b) {
    BRepAlgoAPI_Common op(a, b);
    check(op.IsDone() && !op.HasErrors(), "InvalidGeometry", "Draft corner construction failed");
    return op.Shape();
}
bool hasSolid(const TopoDS_Shape &shape) {
    return TopExp_Explorer(shape, TopAbs_SOLID).More();
}
// True when a result face lies on the drafted face of a profile edge.
bool drafted(const TopoDS_Face &result, const Side &s, gp_Dir normal, double slope) {
    BRepAdaptor_Surface surface(result);
    double u0, u1, v0, v1;
    BRepTools::UVBounds(result, u0, u1, v0, v1);
    int inside = 0;
    for (int i = 1; i < 6; ++i)
        for (int j = 1; j < 6; ++j) {
            auto uv = gp_Pnt2d(u0 + (u1 - u0) * i / 6., v0 + (v1 - v0) * j / 6.);
            if (BRepClass_FaceClassifier(result, uv, 1e-7).State() != TopAbs_IN)
                continue;
            ++inside;
            auto p = surface.Value(uv.X(), uv.Y());
            auto offset = gp_Vec(s.first, p);
            double up = offset.Dot(gp_Vec(normal)), along;
            if (s.arc) {
                auto fromAxis = gp_Vec(s.axis.Location(), p);
                fromAxis -= gp_Vec(normal) * fromAxis.Dot(gp_Vec(normal));
                along = s.towardAxis ? s.radius - fromAxis.Magnitude()
                                     : fromAxis.Magnitude() - s.radius;
            } else
                along = offset.Dot(s.firstSide);
            if (std::abs(along - up * slope) > 1e-6)
                return false;
        }
    return inside > 0;
}
} // namespace
TopoDS_Shape sweptDraft(const TopoDS_Shape &base, BRepPrimAPI_MakePrism &prism, gp_Vec extent,
                        double angle, bool outward, kernel::Part &part, QString id) {
    check(angle > 0 && angle < std::numbers::pi / 2, "InvalidInput",
          "Draft angle must be below 90 degrees");
    auto normal = gp_Dir(extent);
    double height = extent.Magnitude(), slope = std::tan(angle);
    auto polygon = section(height, slope, outward);
    Bnd_Box box;
    BRepBndLib::Add(base, box);
    double reach = 2 * std::sqrt(box.SquareExtent()) + 2 * height * slope + 1;
    std::vector<Side> sides;
    TopTools_ListOfShape tools;
    for (TopExp_Explorer f(base, TopAbs_FACE); f.More(); f.Next()) {
        auto profile = TopoDS::Face(f.Current());
        for (TopExp_Explorer w(profile, TopAbs_WIRE); w.More(); w.Next()) {
            std::vector<Side> loop;
            std::vector<gp_Pnt> joints;
            for (BRepTools_WireExplorer e(TopoDS::Wire(w.Current()), profile); e.More(); e.Next()) {
                loop.push_back(side(profile, e.Current(), normal, outward));
                joints.push_back(BRep_Tool::Pnt(e.CurrentVertex()));
            }
            check(!loop.empty(), "InvalidGeometry", "Empty profile loop");
            for (auto &s : loop)
                tools.Append(wedge(s, polygon, normal));
            // Corner between the previous edge and edge i, at joint i.
            for (size_t i = 0; loop.size() > 1 && i < loop.size(); ++i) {
                auto &a = loop[(i + loop.size() - 1) % loop.size()], &b = loop[i];
                auto at = joints[i];
                bool aFirst = a.first.Distance(at) < a.last.Distance(at);
                bool bFirst = b.first.Distance(at) < b.last.Distance(at);
                auto aSide = aFirst ? a.firstSide : a.lastSide;
                auto bSide = bFirst ? b.firstSide : b.lastSide;
                auto bAway = bFirst ? b.firstTangent : -b.lastTangent;
                double turn = aSide.Dot(bAway);
                if (std::abs(turn) <= 1e-9) {
                    check(aSide.Dot(bSide) > 0, "UnsupportedOperation",
                          "Draft does not support profile cusps");
                    continue; // tangent: the strips meet exactly
                }
                if (turn > 0)
                    continue; // the strips overlap
                auto fan = sweep(
                    face({at.Translated(gp_Vec(normal) * polygon.front().second),
                          at.Translated(aSide * reach + gp_Vec(normal) * polygon.front().second),
                          at.Translated(bSide * reach + gp_Vec(normal) * polygon.front().second)}),
                    gp_Vec(normal) * (polygon[1].second - polygon.front().second));
                auto corner = common(fan, common(carrier(a, polygon, normal, reach),
                                                 carrier(b, polygon, normal, reach)));
                if (hasSolid(corner))
                    tools.Append(corner);
            }
            sides.insert(sides.end(), loop.begin(), loop.end());
        }
    }
    TopTools_ListOfShape arguments;
    arguments.Append(prism.Shape());
    BRepAlgoAPI_BooleanOperation *op;
    BRepAlgoAPI_Cut cut;
    BRepAlgoAPI_Fuse fuse;
    op = outward ? static_cast<BRepAlgoAPI_BooleanOperation *>(&fuse) : &cut;
    op->SetArguments(arguments);
    op->SetTools(tools);
    op->SetNonDestructive(true);
    op->Build();
    check(op->IsDone() && !op->HasErrors(), "InvalidGeometry",
          "Drafted section construction failed");
    op->SimplifyResult();
    auto result = op->Shape();
    kernel::validateShape(result);
    // Faces may vanish on the way up, but the section itself must last to the requested
    // depth: a draft that closes the whole profile earlier is refused, not shortened.
    // The top section is planar, so its height shows at its vertices.
    double base0 = -1e300, top = -1e300;
    for (TopExp_Explorer v(base, TopAbs_VERTEX); v.More() && base0 == -1e300; v.Next())
        base0 = gp_Vec(BRep_Tool::Pnt(TopoDS::Vertex(v.Current())).XYZ()).Dot(gp_Vec(normal));
    for (TopExp_Explorer v(result, TopAbs_VERTEX); v.More(); v.Next())
        top = std::max(
            top, gp_Vec(BRep_Tool::Pnt(TopoDS::Vertex(v.Current())).XYZ()).Dot(gp_Vec(normal)));
    check(top - base0 >= height - 1e-6, "InvalidGeometry",
          "Draft closes the profile before the requested depth");
    kernel::recordShapeHistory(part, id, *op, prism.Shape());
    // Each straight wall becomes the faces on its edge's drafted plane or cone.
    for (auto &s : sides) {
        // Sorted: the Boolean result's face order is not stable between evaluations.
        QStringList faces;
        for (TopExp_Explorer it(result, TopAbs_FACE); it.More(); it.Next())
            if (drafted(TopoDS::Face(it.Current()), s, normal, slope))
                faces.append(kernel::topologyToken(it.Current()));
        faces.sort();
        auto modified = QCborArray::fromStringList(faces);
        for (auto &wall : prism.Generated(s.edge))
            part.history.append(sketch::fields({{"feature", id},
                                                {"input", kernel::topologyToken(wall)},
                                                {"generated", QCborArray{}},
                                                {"modified", modified},
                                                {"deleted", modified.isEmpty()}}));
    }
    return result;
}
} // namespace cad::geometry::modeling
