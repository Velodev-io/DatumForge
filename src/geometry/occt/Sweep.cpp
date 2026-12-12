#include "Sweep.hpp"
#include "LoftSkin.hpp"
#include "ModelingProfiles.hpp"
#include "SpatialCurve.hpp"
#include "SupportReferences.hpp"
#include <BRepAdaptor_CompCurve.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepTools.hxx>
#include <GeomAPI_IntCS.hxx>
#include <Geom_Plane.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <array>
#include <complex>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_GTrsf.hxx>
#include <gp_Mat.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

namespace cad::geometry::modeling {
using domain::check;
constexpr double mm = 1000.0;

namespace {

TopoDS_Wire resolvePathWire(const domain::GeometryReference &ref, bool reverse,
                            const Context &context) {
    if (ref.role == "Edge") {
        auto shape = context.references.topology(ref);
        check(!shape.IsNull() && shape.ShapeType() == TopAbs_EDGE, "ReferenceMissing",
              "Selected path edge is missing");
        BRepBuilderAPI_MakeWire wb(TopoDS::Edge(shape));
        check(wb.IsDone(), "InvalidGeometry", "Path edge wire assembly failed");
        auto w = wb.Wire();
        if (reverse)
            w.Reverse();
        return w;
    }
    if (context.references.derived.contains(ref.object)) {
        auto curves = context.references.derived.value(ref.object);
        check(!curves.empty(), "ReferenceMissing", "Derived path curve is empty");
        BRepBuilderAPI_MakeWire wb;
        for (const auto &c : curves) {
            if (c.point)
                continue;
            wb.Add(BRepBuilderAPI_MakeEdge(c.curve, c.first, c.last).Edge());
        }
        check(wb.IsDone(), "InvalidGeometry", "Derived path wire failed");
        auto w = wb.Wire();
        if (reverse)
            w.Reverse();
        return w;
    }
    if (context.references.spatialSketches.contains(ref.object)) {
        const auto &s = context.references.spatialSketches.value(ref.object);
        if (!ref.entity.isEmpty()) {
            const auto &e = s.entity(ref.entity);
            auto c = spatialEntityCurve(s, e);
            BRepBuilderAPI_MakeWire wb(BRepBuilderAPI_MakeEdge(c.curve, c.first, c.last).Edge());
            check(wb.IsDone(), "InvalidGeometry", "Spatial entity wire failed");
            auto w = wb.Wire();
            if (reverse)
                w.Reverse();
            return w;
        }
    }
    if (context.references.sketches.contains(ref.object)) {
        const auto &s = context.references.sketches.value(ref.object);
        if (!ref.entity.isEmpty()) {
            const auto &e = s.entity(ref.entity);
            auto c = sketchCurve(s, e);
            BRepBuilderAPI_MakeWire wb(BRepBuilderAPI_MakeEdge(c.curve, c.first, c.last).Edge());
            check(wb.IsDone(), "InvalidGeometry", "Sketch entity wire failed");
            auto w = wb.Wire();
            if (reverse)
                w.Reverse();
            return w;
        }
        std::vector<TopoDS_Edge> edges;
        for (const auto &e : s.entities) {
            if (e.construction || e.kind == "Point")
                continue;
            auto c = sketchCurve(s, e);
            edges.push_back(BRepBuilderAPI_MakeEdge(c.curve, c.first, c.last).Edge());
        }
        check(!edges.empty(), "ReferenceMissing", "Sketch path has no edges");
        BRepBuilderAPI_MakeWire wb;
        for (const auto &edge : edges)
            wb.Add(edge);
        check(wb.IsDone(), "InvalidGeometry", "Sketch path wire assembly failed");
        auto w = wb.Wire();
        if (reverse)
            w.Reverse();
        return w;
    }
    auto c = context.references.curve(ref);
    BRepBuilderAPI_MakeWire wb(BRepBuilderAPI_MakeEdge(c.curve, c.first, c.last).Edge());
    check(wb.IsDone(), "InvalidGeometry", "Path wire failed");
    auto w = wb.Wire();
    if (reverse)
        w.Reverse();
    return w;
}

TopoDS_Shape sweepSingleWire(const TopoDS_Wire &pathWire, const TopoDS_Wire &profileWire,
                             const QCborArray &guidesArr, const QCborMap &intent,
                             const Context &context) {
    BRepOffsetAPI_MakePipeShell pipe(pathWire);

    auto corner = intent.value("corner_transition").toString();
    if (corner == "Sharp")
        pipe.SetTransitionMode(BRepBuilderAPI_RightCorner);
    else
        pipe.SetTransitionMode(BRepBuilderAPI_RoundCorner);

    if (!guidesArr.isEmpty()) {
        auto gRef = domain::GeometryReference::parse(guidesArr[0].toMap());
        auto guideWire = resolvePathWire(gRef, false, context);
        pipe.SetMode(guideWire, true, BRepFill_NoContact);
    } else {
        pipe.SetMode(false);
    }

    pipe.Add(profileWire, false, false);
    pipe.Build();
    check(pipe.IsDone(), "InvalidGeometry", "Pipe shell sweep failed");
    check(pipe.MakeSolid(), "InvalidGeometry", "Sweep make solid failed");
    auto shape = pipe.Shape();
    check(!shape.IsNull() && BRepCheck_Analyzer(shape, true).IsValid(), "InvalidGeometry",
          "Sweep result shape is invalid");
    return shape;
}

// Sections at stations along the path for a sweep with two or more guides. Each station's
// section is the start profile mapped in-plane so that its guide pierce points land on the
// guides: a similarity for two guides, an affine map for three (more must fit one affine map).
struct Stations {
    std::vector<gp_GTrsf> maps;
    std::vector<double> parameters;
};

gp_Pnt nearestOnPlane(const Handle(Geom_BSplineCurve) & guide, const gp_Pln &plane,
                      const gp_Pnt &around) {
    Handle(Geom_Plane) surface = new Geom_Plane(plane);
    GeomAPI_IntCS intersection(guide, surface);
    check(intersection.IsDone() && intersection.NbPoints() > 0, "InvalidGeometry",
          "A sweep guide does not cross the profile plane along the path");
    gp_Pnt best = intersection.Point(1);
    for (int i = 2; i <= intersection.NbPoints(); ++i)
        if (intersection.Point(i).Distance(around) < best.Distance(around))
            best = intersection.Point(i);
    return best;
}

// 2D affine map (a11 a12 b1 / a21 a22 b2) taking `from` to `to`.
std::array<double, 6> planeMap(const std::vector<gp_XY> &from, const std::vector<gp_XY> &to) {
    if (from.size() == 2) {
        const std::complex<double> q1(from[0].X(), from[0].Y()), q2(from[1].X(), from[1].Y());
        const std::complex<double> g1(to[0].X(), to[0].Y()), g2(to[1].X(), to[1].Y());
        check(std::abs(q2 - q1) > 1e-9, "InvalidGeometry",
              "Two sweep guides pierce the profile at one point");
        const auto a = (g2 - g1) / (q2 - q1);
        const auto b = g1 - a * q1;
        return {a.real(), -a.imag(), b.real(), a.imag(), a.real(), b.imag()};
    }
    // Least squares over [x y 1] for each output coordinate.
    double m[3][3] = {}, rx[3] = {}, ry[3] = {};
    for (size_t i = 0; i < from.size(); ++i) {
        const double row[3] = {from[i].X(), from[i].Y(), 1};
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c)
                m[r][c] += row[r] * row[c];
            rx[r] += row[r] * to[i].X();
            ry[r] += row[r] * to[i].Y();
        }
    }
    gp_Mat matrix(m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2]);
    check(std::abs(matrix.Determinant()) > 1e-18, "InvalidGeometry",
          "Sweep guides pierce the profile on one line");
    const gp_Mat inverse = matrix.Inverted();
    const gp_XYZ x = inverse * gp_XYZ(rx[0], rx[1], rx[2]),
                 y = inverse * gp_XYZ(ry[0], ry[1], ry[2]);
    std::array<double, 6> result{x.X(), x.Y(), x.Z(), y.X(), y.Y(), y.Z()};
    for (size_t i = 0; i < from.size(); ++i) {
        const gp_XY mapped(result[0] * from[i].X() + result[1] * from[i].Y() + result[2],
                           result[3] * from[i].X() + result[4] * from[i].Y() + result[5]);
        check((mapped - to[i]).Modulus() <= 1e-4, "UnsupportedOperation",
              "These sweep guides cannot be met by one affine map of the profile; more than "
              "three guides must stay affinely related");
    }
    return result;
}

Stations guideStations(const TopoDS_Wire &path, const gp_Pln &profilePlane,
                       const TopoDS_Wire &profile,
                       const std::vector<Handle(Geom_BSplineCurve)> &guides, int count) {
    BRepAdaptor_CompCurve curve(path);
    const double t0 = curve.FirstParameter(), t1 = curve.LastParameter();
    gp_Pnt p0;
    gp_Vec tangent0;
    curve.D1(t0, p0, tangent0);
    gp_Dir n0 = profilePlane.Axis().Direction();
    check(std::abs(gp_Vec(n0).Dot(tangent0.Normalized())) > 1 - 1e-6, "UnsupportedOperation",
          "A sweep with several guides needs its profile normal to the path at the start");
    if (gp_Vec(n0).Dot(tangent0) < 0)
        n0.Reverse();
    const gp_Pnt o0 =
        p0.Translated(gp_Vec(n0) * -gp_Vec(n0).Dot(gp_Vec(profilePlane.Location(), p0)));
    std::vector<gp_Pnt> pierce;
    for (const auto &guide : guides) {
        auto q = nearestOnPlane(guide, profilePlane, o0);
        BRepExtrema_DistShapeShape onProfile(BRepBuilderAPI_MakeVertex(q).Vertex(), profile);
        check(onProfile.IsDone() && onProfile.Value() <= 1e-4, "InvalidGeometry",
              "Every sweep guide must pass through the profile");
        pierce.push_back(q);
    }
    gp_Dir x0 = profilePlane.XAxis().Direction();
    gp_Dir y0 = n0.Crossed(x0);
    std::vector<gp_XY> from;
    for (const auto &q : pierce)
        from.push_back({gp_Vec(o0, q).Dot(gp_Vec(x0)), gp_Vec(o0, q).Dot(gp_Vec(y0))});
    Stations result;
    gp_Dir x = x0;
    std::vector<gp_Pnt> previous = pierce;
    for (int j = 0; j <= count; ++j) {
        const double t = t0 + (t1 - t0) * j / count;
        gp_Pnt p;
        gp_Vec tangent;
        curve.D1(t, p, tangent);
        check(tangent.Magnitude() > 1e-12, "InvalidGeometry", "Sweep path has no tangent");
        const gp_Dir z(tangent);
        // Transport the in-plane x axis without twist.
        gp_Vec projected = gp_Vec(x) - gp_Vec(z) * gp_Vec(x).Dot(gp_Vec(z));
        check(projected.Magnitude() > 1e-9, "InvalidGeometry", "Sweep path turns too sharply");
        x = gp_Dir(projected);
        const gp_Dir y = z.Crossed(x);
        std::vector<gp_XY> to;
        for (size_t g = 0; g < guides.size(); ++g) {
            auto point = j == 0 ? pierce[g] : nearestOnPlane(guides[g], gp_Pln(p, z), previous[g]);
            previous[g] = point;
            to.push_back({gp_Vec(p, point).Dot(gp_Vec(x)), gp_Vec(p, point).Dot(gp_Vec(y))});
        }
        const auto a = planeMap(from, to);
        // p' = p + X (a11 u + a12 v + b1) + Y (a21 u + a22 v + b2) + Z w, with (u, v, w) the
        // start-frame coordinates of the point relative to o0.
        gp_Mat start(gp_XYZ(x0.XYZ()), gp_XYZ(y0.XYZ()), gp_XYZ(n0.XYZ()));
        start.Transpose(); // rows: x0, y0, n0
        gp_Mat plane(a[0], a[1], 0, a[3], a[4], 0, 0, 0, 1);
        gp_Mat station(gp_XYZ(x.XYZ()), gp_XYZ(y.XYZ()), gp_XYZ(z.XYZ())); // columns
        const gp_Mat linear = station * plane * start;
        const gp_XYZ shift = p.XYZ() + x.XYZ() * a[2] + y.XYZ() * a[5] - linear * o0.XYZ();
        gp_GTrsf map;
        map.SetVectorialPart(linear);
        map.SetTranslationPart(shift);
        result.maps.push_back(map);
        result.parameters.push_back(t);
    }
    return result;
}

TopoDS_Shape stationSweep(const TopoDS_Wire &path, const TopoDS_Wire &profile,
                          const Stations &stations, const QCborMap &intent) {
    BRepOffsetAPI_MakePipeShell pipe(path);
    pipe.SetTransitionMode(intent.value("corner_transition").toString() == "Sharp"
                               ? BRepBuilderAPI_RightCorner
                               : BRepBuilderAPI_RoundCorner);
    pipe.SetMode(false);
    for (size_t j = 0; j < stations.maps.size(); ++j) {
        BRepBuilderAPI_GTransform mapped(profile, stations.maps[j], true);
        check(mapped.IsDone(), "InvalidGeometry", "Sweep section could not be placed");
        pipe.Add(TopoDS::Wire(mapped.Shape()), false, false);
    }
    pipe.Build();
    check(pipe.IsDone(), "InvalidGeometry", "Guided sweep failed");
    check(pipe.MakeSolid(), "InvalidGeometry", "Guided sweep make solid failed");
    auto shape = pipe.Shape();
    check(!shape.IsNull() && BRepCheck_Analyzer(shape, true).IsValid(), "InvalidGeometry",
          "Guided sweep result shape is invalid");
    return shape;
}

// Largest distance from the guides to the swept surface, sampled between the stations.
double guideDeviation(const TopoDS_Shape &shape, const TopoDS_Wire &path,
                      const std::vector<Handle(Geom_BSplineCurve)> &guides,
                      const Stations &stations) {
    BRepAdaptor_CompCurve curve(path);
    double worst = 0;
    for (size_t j = 0; j + 1 < stations.parameters.size(); ++j) {
        for (double f : {0.25, 0.5, 0.75}) {
            const double t =
                stations.parameters[j] + (stations.parameters[j + 1] - stations.parameters[j]) * f;
            gp_Pnt p;
            gp_Vec tangent;
            curve.D1(t, p, tangent);
            for (const auto &guide : guides) {
                auto point = nearestOnPlane(guide, gp_Pln(p, gp_Dir(tangent)), p);
                BRepExtrema_DistShapeShape d(BRepBuilderAPI_MakeVertex(point).Vertex(), shape);
                check(d.IsDone(), "InvalidGeometry", "Guided sweep deviation check failed");
                worst = std::max(worst, d.Value());
            }
        }
    }
    return worst;
}

} // namespace

TopoDS_Shape sweep(const TopoDS_Shape & /*target*/, const QCborMap &intent, const Context &context,
                   kernel::Part &part, QString owner) {
    try {
        auto pathObj = intent.value("path").toMap();
        auto pathRef = domain::GeometryReference::parse(pathObj.value("reference").toMap());
        bool reversePath = pathObj.value("reverse").toBool();
        auto pathWire = resolvePathWire(pathRef, reversePath, context);

        auto guidesArr = intent.value("guides").toArray();
        check(intent.value("start_tangency") == "None" && intent.value("end_tangency") == "None",
              "UnsupportedOperation", "Explicit sweep end tangency is unavailable");
        auto profileObj = intent.value("profile").toMap();
        auto profileType = profileObj.value("type").toString();
        auto thinObj = intent.value("thin").toMap();
        auto thinMode = thinObj.value("mode").toString();

        TopoDS_Shape tool;

        if (guidesArr.size() >= 2) {
            check(thinMode == "Solid", "UnsupportedOperation",
                  "Thin sweeps take at most one guide");
            std::vector<Handle(Geom_BSplineCurve)> guides;
            for (auto value : guidesArr)
                guides.push_back(skin::chain(resolvePathWire(
                    domain::GeometryReference::parse(value.toMap()), false, context)));
            gp_Pln plane;
            std::vector<std::pair<TopoDS_Wire, std::vector<TopoDS_Wire>>> regions;
            if (profileType == "Circular") {
                BRepAdaptor_CompCurve comp(pathWire);
                gp_Pnt p0;
                gp_Vec t0;
                comp.D1(comp.FirstParameter(), p0, t0);
                gp_Ax2 axes(p0, gp_Dir(t0));
                plane = gp_Pln(gp_Ax3(axes));
                gp_Circ c(axes, profileObj.value("diameter").toDouble() * mm / 2.0);
                regions.push_back(
                    {BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(c).Edge()).Wire(), {}});
            } else {
                auto sketchId = profileObj.value("sketch").toString();
                check(context.references.sketches.contains(sketchId), "ReferenceMissing",
                      "Sweep profile sketch is missing");
                auto prof = modelingProfile(context.references.sketches.value(sketchId), profileObj,
                                            thinObj);
                plane = prof.plane;
                for (TopExp_Explorer f(prof.shape, TopAbs_FACE); f.More(); f.Next()) {
                    const auto face = TopoDS::Face(f.Current());
                    std::vector<TopoDS_Wire> holes;
                    auto outer = BRepTools::OuterWire(face);
                    for (TopExp_Explorer w(face, TopAbs_WIRE); w.More(); w.Next())
                        if (!w.Current().IsSame(outer))
                            holes.push_back(TopoDS::Wire(w.Current()));
                    regions.push_back({outer, holes});
                }
                check(regions.size() == 1, "UnsupportedOperation",
                      "A sweep with several guides takes one closed profile region");
            }
            // Refine the stations until every guide lies on the result within 1 um.
            constexpr double tolerance = 1e-3;
            double deviation = 0;
            for (int count = 16; count <= 128; count *= 2) {
                auto stations =
                    guideStations(pathWire, plane, regions.front().first, guides, count);
                tool = stationSweep(pathWire, regions.front().first, stations, intent);
                for (const auto &hole : regions.front().second) {
                    BRepAlgoAPI_Cut cut(tool, stationSweep(pathWire, hole, stations, intent));
                    check(cut.IsDone() && !cut.HasErrors(), "InvalidGeometry",
                          "Hole subtraction in sweep failed");
                    tool = cut.Shape();
                }
                deviation = guideDeviation(tool, pathWire, guides, stations);
                if (deviation <= tolerance)
                    break;
            }
            check(deviation <= tolerance, "InvalidGeometry",
                  QString("The sweep does not follow its guides within 0.001 mm (%1 mm)")
                      .arg(deviation));
            kernel::validateShape(tool);
            return tool;
        }

        if (profileType == "Circular") {
            double diameter = profileObj.value("diameter").toDouble() * mm;
            double radius = diameter / 2.0;

            BRepAdaptor_CompCurve comp(pathWire);
            gp_Pnt p0;
            gp_Vec t0;
            comp.D1(comp.FirstParameter(), p0, t0);
            if (t0.Magnitude() < 1e-9)
                t0 = gp_Vec(0, 0, 1);
            else
                t0.Normalize();

            gp_Ax2 axes(p0, gp_Dir(t0));

            if (thinMode == "Solid") {
                gp_Circ c(axes, radius);
                auto wire = BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(c).Edge()).Wire();
                tool = sweepSingleWire(pathWire, wire, guidesArr, intent, context);
            } else {
                double rOut = radius, rIn = radius;
                if (thinMode == "OneDirection") {
                    double t = thinObj.value("thickness").toDouble() * mm;
                    if (thinObj.value("reverse").toBool()) {
                        rIn = radius;
                        rOut = radius + t;
                    } else {
                        rOut = radius;
                        rIn = radius - t;
                    }
                } else if (thinMode == "Midplane") {
                    double t = thinObj.value("thickness").toDouble() * mm;
                    rOut = radius + t / 2.0;
                    rIn = radius - t / 2.0;
                } else if (thinMode == "TwoDirection") {
                    double t1 = thinObj.value("thickness1").toDouble() * mm;
                    double t2 = thinObj.value("thickness2").toDouble() * mm;
                    rIn = radius - t1;
                    rOut = radius + t2;
                }
                check(rIn > 1e-6 && rOut > rIn + 1e-6, "InvalidGeometry",
                      "Thin circular sweep radius collapsed");

                gp_Circ cOut(axes, rOut), cIn(axes, rIn);
                auto wOut = BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(cOut).Edge()).Wire();
                auto wIn = BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(cIn).Edge()).Wire();

                auto solidOut = sweepSingleWire(pathWire, wOut, guidesArr, intent, context);
                auto solidIn = sweepSingleWire(pathWire, wIn, guidesArr, intent, context);

                BRepAlgoAPI_Cut cut(solidOut, solidIn);
                cut.Build();
                check(cut.IsDone() && !cut.HasErrors(), "InvalidGeometry",
                      "Thin sweep subtraction failed");
                tool = cut.Shape();
            }
        } else {
            // Profile is Sketch
            auto sketchId = profileObj.value("sketch").toString();
            check(context.references.sketches.contains(sketchId), "ReferenceMissing",
                  "Sweep profile sketch is missing");
            const auto &sk = context.references.sketches.value(sketchId);

            auto prof = modelingProfile(sk, profileObj, thinObj);

            // If prof.shape contains faces, sweep outer and cut inner holes
            std::vector<TopoDS_Face> faces;
            for (TopExp_Explorer ex(prof.shape, TopAbs_FACE); ex.More(); ex.Next())
                faces.push_back(TopoDS::Face(ex.Current()));

            if (!faces.empty()) {
                TopoDS_Shape combined;
                for (const auto &face : faces) {
                    auto outerWire = BRepTools::OuterWire(face);
                    auto faceSolid =
                        sweepSingleWire(pathWire, outerWire, guidesArr, intent, context);

                    // Cut holes if present
                    for (TopExp_Explorer wex(face, TopAbs_WIRE); wex.More(); wex.Next()) {
                        auto w = TopoDS::Wire(wex.Current());
                        if (w.IsSame(outerWire))
                            continue;
                        auto holeSolid = sweepSingleWire(pathWire, w, guidesArr, intent, context);
                        BRepAlgoAPI_Cut cut(faceSolid, holeSolid);
                        cut.Build();
                        check(cut.IsDone() && !cut.HasErrors(), "InvalidGeometry",
                              "Hole subtraction in sweep failed");
                        faceSolid = cut.Shape();
                    }
                    if (combined.IsNull())
                        combined = faceSolid;
                    else {
                        BRepAlgoAPI_Fuse fuse(combined, faceSolid);
                        fuse.Build();
                        check(fuse.IsDone() && !fuse.HasErrors(), "InvalidGeometry",
                              "Multi-face sweep union failed");
                        combined = fuse.Shape();
                    }
                }
                tool = combined;
            } else {
                check(!prof.open, "UnsupportedOperation",
                      "Sweep with an open, zero-thickness cut profile is unavailable");
                TopTools_IndexedMapOfShape wireMap;
                TopExp::MapShapes(prof.shape, TopAbs_WIRE, wireMap);
                check(wireMap.Extent() >= 1, "InvalidGeometry", "No wires in sweep profile");
                tool =
                    sweepSingleWire(pathWire, TopoDS::Wire(wireMap(1)), guidesArr, intent, context);
            }
        }

        kernel::validateShape(tool);
        return tool;
    } catch (const Standard_Failure &e) {
        throw domain::Error("InvalidGeometry",
                            QString("Sweep exact evaluation failed: ") + e.GetMessageString());
    }
}

} // namespace cad::geometry::modeling
