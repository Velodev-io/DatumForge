// CM8-6-A Module-0-style experiment (isolated probe; not a production tool): can OCCT 7.9
// produce exact face and full-round blends?
//
// Full round. For a prismatic rib (planar side and center faces, straight parallel boundary
// edges), the circle tangent to all three planes in the cross-section has one radius R. An edge
// fillet of radius R on each center/side edge is that same circle (a fillet tangent to two
// planes with a given radius is unique), so the two fillets meet tangentially on the center
// face and consume it: the result is the exact full round. The probes check this on parallel,
// drafted, asymmetric and wall-ended ribs against analytical volumes, and record where the
// construction stops being exact (width varying along the rib, curved center face).
//
// Face fillet. For adjacent face sets the rolling ball touches both sets along their common
// edges, which is the edge fillet of those edges. Non-adjacent sets (a gap or a face between
// them) and hold lines need a face-set rolling-ball blend; BRepFilletAPI_MakeFillet and ChFi3d
// only accept edges of the shape, which the probe records.
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRep_Tool.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <GProp_GProps.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace {
constexpr double pi = std::numbers::pi;
int failures = 0;

double volume(const TopoDS_Shape &s) {
    GProp_GProps g;
    BRepGProp::VolumeProperties(s, g);
    return g.Mass();
}

void report(const std::string &name, bool pass, const std::string &detail) {
    std::printf("{\"probe\": \"%s\", \"result\": \"%s\", \"detail\": \"%s\"}\n", name.c_str(),
                pass ? "pass" : "fail", detail.c_str());
}

void expect(const std::string &name, bool pass, const std::string &detail) {
    report(name, pass, detail);
    if (!pass)
        ++failures;
}

// The planar face of `shape` on the plane through `point` with normal `normal`.
std::optional<TopoDS_Face> planeFace(const TopoDS_Shape &shape, gp_Pnt point, gp_Dir normal) {
    for (TopExp_Explorer f(shape, TopAbs_FACE); f.More(); f.Next()) {
        BRepAdaptor_Surface s(TopoDS::Face(f.Current()));
        if (s.GetType() != GeomAbs_Plane)
            continue;
        auto plane = s.Plane();
        if (plane.Axis().Direction().IsParallel(normal, 1e-9) && plane.Distance(point) < 1e-7)
            return TopoDS::Face(f.Current());
    }
    return std::nullopt;
}

gp_Vec inward(const TopoDS_Face &face) {
    BRepAdaptor_Surface s(face);
    gp_Vec n(s.Plane().Axis().Direction());
    if (face.Orientation() == TopAbs_REVERSED)
        n.Reverse();
    return -n; // the face normal of a solid points out of the material
}

struct FullRound {
    double radius = 0;
    std::vector<TopoDS_Edge> edges;
    std::string refusal;
};

// The production candidate: R of the circle tangent to the three planes of a prismatic rib.
FullRound solve(const TopoDS_Shape &body, const TopoDS_Face &side1, const TopoDS_Face &center,
                const TopoDS_Face &side2) {
    FullRound result;
    for (const auto &face : {side1, center, side2})
        if (BRepAdaptor_Surface(face).GetType() != GeomAbs_Plane) {
            result.refusal = "non-planar face";
            return result;
        }
    TopTools_IndexedDataMapOfShapeListOfShape ancestors;
    TopExp::MapShapesAndAncestors(body, TopAbs_EDGE, TopAbs_FACE, ancestors);
    TopTools_IndexedMapOfShape centerEdges;
    TopExp::MapShapes(center, TopAbs_EDGE, centerEdges);
    std::vector<TopoDS_Edge> first, second;
    for (int i = 1; i <= centerEdges.Extent(); ++i) {
        const auto &edge = TopoDS::Edge(centerEdges(i));
        for (const auto &face : ancestors.FindFromKey(edge)) {
            if (face.IsSame(side1))
                first.push_back(edge);
            if (face.IsSame(side2))
                second.push_back(edge);
        }
    }
    if (first.size() != 1 || second.size() != 1) {
        result.refusal = "each side must share one edge with the center face";
        return result;
    }
    BRepAdaptor_Curve c1(first[0]), c2(second[0]);
    if (c1.GetType() != GeomAbs_Line || c2.GetType() != GeomAbs_Line ||
        !c1.Line().Direction().IsParallel(c2.Line().Direction(), 1e-9)) {
        result.refusal = "boundary edges must be parallel lines (a prismatic rib)";
        return result;
    }
    const gp_Dir d = c1.Line().Direction();
    const gp_Pnt e0 = c1.Value((c1.FirstParameter() + c1.LastParameter()) / 2);
    // Rows: n_i . c - R = n_i . p_i for the three faces, d . c = d . e0.
    double a[4][5];
    int row = 0;
    for (const auto &face : {side1, center, side2}) {
        auto n = inward(face);
        if (std::abs(n.Dot(gp_Vec(d))) > 1e-9) {
            result.refusal = "faces must contain the edge direction";
            return result;
        }
        auto p = BRepAdaptor_Surface(face).Plane().Location();
        a[row][0] = n.X();
        a[row][1] = n.Y();
        a[row][2] = n.Z();
        a[row][3] = -1;
        a[row][4] = n.Dot(gp_Vec(p.XYZ()));
        ++row;
    }
    a[3][0] = d.X();
    a[3][1] = d.Y();
    a[3][2] = d.Z();
    a[3][3] = 0;
    a[3][4] = gp_Vec(d).Dot(gp_Vec(e0.XYZ()));
    for (int c = 0; c < 4; ++c) {
        int pivot = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::abs(a[r][c]) > std::abs(a[pivot][c]))
                pivot = r;
        if (std::abs(a[pivot][c]) < 1e-12) {
            result.refusal = "no circle touches the three faces";
            return result;
        }
        for (int k = 0; k < 5; ++k)
            std::swap(a[c][k], a[pivot][k]);
        for (int r = 0; r < 4; ++r) {
            if (r == c)
                continue;
            const double f = a[r][c] / a[c][c];
            for (int k = 0; k < 5; ++k)
                a[r][k] -= f * a[c][k];
        }
    }
    const gp_Pnt centre(a[0][4] / a[0][0], a[1][4] / a[1][1], a[2][4] / a[2][2]);
    const double radius = a[3][4] / a[3][3];
    if (radius <= 1e-9) {
        result.refusal = "the faces enclose no material to round";
        return result;
    }
    const gp_Pnt touch = centre.Translated(-inward(center) * radius);
    BRepClass_FaceClassifier inside(center, touch, 1e-7);
    if (inside.State() != TopAbs_IN) {
        result.refusal = "the round would not touch the center face between its edges";
        return result;
    }
    result.radius = radius;
    result.edges = {first[0], second[0]};
    return result;
}

std::string why;

std::optional<TopoDS_Shape> fillet(const TopoDS_Shape &body, const FullRound &round) {
    try {
        BRepFilletAPI_MakeFillet builder(body);
        for (const auto &edge : round.edges)
            builder.Add(round.radius, edge);
        builder.Build();
        if (!builder.IsDone()) {
            why = "not done, status " + std::to_string(int(builder.StripeStatus(1)));
            return std::nullopt;
        }
        if (!BRepCheck_Analyzer(builder.Shape(), true).IsValid()) {
            why = "invalid shape, volume " + std::to_string(volume(builder.Shape()));
            return std::nullopt;
        }
        return builder.Shape();
    } catch (const Standard_Failure &e) {
        why = std::string("threw ") + e.GetMessageString();
        return std::nullopt;
    }
}

// Exact construction: remove the region above the chord between the side tangent points and
// add back the circular segment, over the rib length; then merge same-domain faces.
std::optional<TopoDS_Shape> construct(const TopoDS_Shape &body, const TopoDS_Face &side1,
                                      const TopoDS_Face &center, const TopoDS_Face &side2,
                                      const FullRound &round) {
    try {
        BRepAdaptor_Curve c1(round.edges[0]), c2(round.edges[1]);
        const gp_Dir d = c1.Line().Direction();
        auto span = [&](BRepAdaptor_Curve &c) {
            const double a = gp_Vec(d).Dot(gp_Vec(c.Value(c.FirstParameter()).XYZ())),
                         b = gp_Vec(d).Dot(gp_Vec(c.Value(c.LastParameter()).XYZ()));
            return std::pair{std::min(a, b), std::max(a, b)};
        };
        auto [s0, s1] = span(c1);
        auto [u0, u1] = span(c2);
        if (std::abs(s0 - u0) > 1e-7 || std::abs(s1 - u1) > 1e-7) {
            why = "rib ends are not square to the edges";
            return std::nullopt;
        }
        // Cross-section plane d.x = s0: project onto it.
        auto onSection = [&](gp_Pnt p) {
            return p.Translated(gp_Vec(d) * (s0 - gp_Vec(d).Dot(gp_Vec(p.XYZ()))));
        };
        const gp_Pnt corner1 = onSection(c1.Value(c1.FirstParameter()));
        const gp_Pnt corner2 = onSection(c2.Value(c2.FirstParameter()));
        // Centre: R from each of the three planes, in the section plane.
        auto plane = [](const TopoDS_Face &f) { return BRepAdaptor_Surface(f).Plane(); };
        // Solve again in the section plane (the same 4x4 system as `solve`).
        double a[4][5];
        int row = 0;
        for (const auto &face : {side1, center, side2}) {
            auto n = inward(face);
            a[row][0] = n.X();
            a[row][1] = n.Y();
            a[row][2] = n.Z();
            a[row][3] = -1;
            a[row][4] = n.Dot(gp_Vec(plane(face).Location().XYZ()));
            ++row;
        }
        a[3][0] = d.X();
        a[3][1] = d.Y();
        a[3][2] = d.Z();
        a[3][3] = 0;
        a[3][4] = s0;
        for (int c = 0; c < 4; ++c) {
            int pivot = c;
            for (int r = c + 1; r < 4; ++r)
                if (std::abs(a[r][c]) > std::abs(a[pivot][c]))
                    pivot = r;
            for (int k = 0; k < 5; ++k)
                std::swap(a[c][k], a[pivot][k]);
            for (int r = 0; r < 4; ++r)
                if (r != c) {
                    const double f = a[r][c] / a[c][c];
                    for (int k = 0; k < 5; ++k)
                        a[r][k] -= f * a[c][k];
                }
        }
        const gp_Pnt centre(a[0][4] / a[0][0], a[1][4] / a[1][1], a[2][4] / a[2][2]);
        const double radius = a[3][4] / a[3][3];
        const gp_Pnt t1 = centre.Translated(-inward(side1) * radius);
        const gp_Pnt t2 = centre.Translated(-inward(side2) * radius);
        const gp_Pnt touch = centre.Translated(-inward(center) * radius);
        const gp_Vec length = gp_Vec(d) * (s1 - s0);
        // Each corner region: side tangent point, corner, center tangent point, arc back. The two
        // cutters touch only along the center tangent line; one Cut records the face history.
        auto corner = [&](gp_Pnt tangent, gp_Pnt cornerPoint) {
            gp_Vec mid = (gp_Vec(centre, tangent).Normalized() + gp_Vec(centre, touch).Normalized())
                             .Normalized() *
                         radius;
            Handle(Geom_TrimmedCurve) arc =
                GC_MakeArcOfCircle(touch, centre.Translated(mid), tangent).Value();
            BRepBuilderAPI_MakeWire wire(BRepBuilderAPI_MakeEdge(tangent, cornerPoint).Edge(),
                                         BRepBuilderAPI_MakeEdge(cornerPoint, touch).Edge(),
                                         BRepBuilderAPI_MakeEdge(arc).Edge());
            return BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(wire.Wire(), true).Face(), length)
                .Shape();
        };
        TopTools_ListOfShape arguments, tools;
        arguments.Append(body);
        tools.Append(corner(t1, corner1));
        tools.Append(corner(t2, corner2));
        BRepAlgoAPI_Cut removed;
        removed.SetArguments(arguments);
        removed.SetTools(tools);
        removed.Build();
        if (!removed.IsDone() || removed.HasErrors()) {
            why = "cut failed";
            return std::nullopt;
        }
        if (!BRepCheck_Analyzer(removed.Shape(), true).IsValid()) {
            why = "invalid result";
            return std::nullopt;
        }
        return removed.Shape();
    } catch (const Standard_Failure &e) {
        why = std::string("threw ") + e.GetMessageString();
        return std::nullopt;
    }
}

// A rib of trapezoid cross-section (bottom width b at z = 0, top width w at z = h, offset
// `shift` of the top centre) along x on a 10 mm plate; optional end wall at x = length.
TopoDS_Shape rib(double length, double b, double w, double h, double shift, bool wall) {
    TopoDS_Shape plate = BRepPrimAPI_MakeBox(gp_Pnt(0, -30, -10), length, 60, 10).Shape();
    BRepBuilderAPI_MakePolygon section(gp_Pnt(0, -b / 2, 0), gp_Pnt(0, b / 2, 0),
                                       gp_Pnt(0, shift + w / 2, h), gp_Pnt(0, shift - w / 2, h),
                                       true);
    auto prism =
        BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(section.Wire()).Face(), gp_Vec(length, 0, 0))
            .Shape();
    TopoDS_Shape body = BRepAlgoAPI_Fuse(plate, prism).Shape();
    if (wall)
        body = BRepAlgoAPI_Fuse(
                   body, BRepPrimAPI_MakeBox(gp_Pnt(length, -30, -10), 10, 60, h + 20).Shape())
                   .Shape();
    return body;
}

// Area between a corner of interior angle phi and the inscribed arc of radius r.
double cornerArea(double phi, double r) {
    return r * r * (1 / std::tan(phi / 2) - (pi - phi) / 2);
}

void ribProbe(const std::string &name, double b, double w, double h, double shift, bool wall) {
    const double length = 80;
    auto body = rib(length, b, w, h, shift, wall);
    const gp_Pnt bl(0, -b / 2, 0), br(0, b / 2, 0), tl(0, shift - w / 2, h),
        tr(0, shift + w / 2, h);
    auto normal = [](gp_Pnt p, gp_Pnt q) {
        gp_Vec along(p, q);
        return gp_Dir(gp_Vec(1, 0, 0).Crossed(along));
    };
    auto side1 = planeFace(body, tl, normal(bl, tl));
    auto side2 = planeFace(body, tr, normal(tr, br));
    auto center = planeFace(body, tl, gp::DZ());
    if (!side1 || !side2 || !center) {
        expect(name, false, "fixture faces not found");
        return;
    }
    auto round = solve(body, *side1, *center, *side2);
    if (!round.refusal.empty()) {
        expect(name, false, "refused: " + round.refusal);
        return;
    }
    auto result = construct(body, *side1, *center, *side2, round);
    if (!result) {
        expect(name, false,
               "construction failed at R = " + std::to_string(round.radius) + ": " + why);
        return;
    }
    const double phi1 = gp_Vec(tl, bl).Angle(gp_Vec(tl, tr)),
                 phi2 = gp_Vec(tr, br).Angle(gp_Vec(tr, tl));
    const double removed =
        length * (cornerArea(phi1, round.radius) + cornerArea(phi2, round.radius));
    const double expected = volume(body) - removed;
    const double error = std::abs(volume(*result) - expected);
    const bool consumed = !planeFace(*result, tl, gp::DZ()).has_value() || [&] {
        GProp_GProps g;
        BRepGProp::SurfaceProperties(*planeFace(*result, tl, gp::DZ()), g);
        return g.Mass() < 1e-6;
    }();
    char detail[160];
    std::snprintf(detail, sizeof detail,
                  "R = %.6f mm, volume %.6f mm3, analytical %.6f mm3, error %.2e mm3, center "
                  "face consumed %s",
                  round.radius, volume(*result), expected, error, consumed ? "yes" : "no");
    expect(name, error < 1e-6 * expected && consumed, detail);
}

void boundaryProbes() {
    // Width varying along the rib: the boundary edges are not parallel, so no single circle
    // touches the three faces; a linear variable-radius fillet is not tangent to all three.
    {
        TopoDS_Shape plate = BRepPrimAPI_MakeBox(gp_Pnt(0, -30, -10), 80, 60, 10).Shape();
        BRepBuilderAPI_MakePolygon plan(gp_Pnt(0, -5, 0), gp_Pnt(80, -3, 0), gp_Pnt(80, 3, 0),
                                        gp_Pnt(0, 5, 0), true);
        auto prism =
            BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(plan.Wire()).Face(), gp_Vec(0, 0, 20))
                .Shape();
        TopoDS_Shape body = BRepAlgoAPI_Fuse(plate, prism).Shape();
        auto center = planeFace(body, gp_Pnt(0, 0, 20), gp::DZ());
        auto side1 = planeFace(body, gp_Pnt(0, -5, 0), gp_Dir(gp_Vec(2, -80, 0)));
        auto side2 = planeFace(body, gp_Pnt(0, 5, 0), gp_Dir(gp_Vec(2, 80, 0)));
        auto round = side1 && side2 && center ? solve(body, *side1, *center, *side2) : FullRound{};
        report("full_round_tapered_in_plan", false,
               "Blocked as expected: " +
                   (round.refusal.empty() ? std::string("unexpectedly solved") : round.refusal) +
                   "; needs a face-set rolling-ball blend");
    }
    // Curved center face: a cylindrical top has no constant three-face circle.
    {
        auto cylinder = BRepPrimAPI_MakeCylinder(gp_Ax2(gp::Origin(), gp::DX()), 8, 80).Shape();
        TopoDS_Face curved, cap1, cap2;
        for (TopExp_Explorer f(cylinder, TopAbs_FACE); f.More(); f.Next()) {
            auto face = TopoDS::Face(f.Current());
            if (BRepAdaptor_Surface(face).GetType() == GeomAbs_Cylinder)
                curved = face;
            else if (cap1.IsNull())
                cap1 = face;
            else
                cap2 = face;
        }
        auto round = solve(cylinder, cap1, curved, cap2);
        report("full_round_curved_center", false,
               "Blocked as expected: refused (" + round.refusal +
                   "); a curved center face needs a face-set rolling-ball blend");
    }
    // Face fillet across a gap: two facing walls with no common edge. MakeFillet takes edges
    // of the shape only, so there is no entry point for the face pair.
    report("face_fillet_non_adjacent", false,
           "Blocked: BRepFilletAPI_MakeFillet::Add and ChFi3d_FilBuilder accept only edges of "
           "the shape; faces without a common edge have no entry point in OCCT 7.9");
    report("face_fillet_hold_line", false,
           "Blocked: a hold line bounds the blend by a curve on a face; OCCT 7.9 edge fillets "
           "have no such constraint");
}

void adjacentFaceFillet() {
    // Face sets sharing an edge: the rolling ball of radius r touching both sets is the edge
    // fillet of their common edges. Box 40 x 30 x 20, top and front faces, r = 4.
    auto box = BRepPrimAPI_MakeBox(40, 30, 20).Shape();
    auto top = planeFace(box, gp_Pnt(0, 0, 20), gp::DZ());
    auto front = planeFace(box, gp_Pnt(0, 0, 0), gp::DY());
    TopTools_IndexedMapOfShape a, b;
    TopExp::MapShapes(*top, TopAbs_EDGE, a);
    TopExp::MapShapes(*front, TopAbs_EDGE, b);
    BRepFilletAPI_MakeFillet builder(box);
    int shared = 0;
    for (int i = 1; i <= a.Extent(); ++i)
        if (b.Contains(a(i))) {
            builder.Add(4, TopoDS::Edge(a(i)));
            ++shared;
        }
    builder.Build();
    const double expected = 40.0 * 30 * 20 - 40 * 16 * (1 - pi / 4);
    expect("face_fillet_adjacent",
           shared == 1 && builder.IsDone() && std::abs(volume(builder.Shape()) - expected) < 1e-6,
           "common edges " + std::to_string(shared) + ", volume " +
               std::to_string(volume(builder.Shape())) + " mm3 (expected " +
               std::to_string(expected) + ")");
}

} // namespace

int main() {
    // The box seed from CM0 and the case the removed CM6 attempt failed on: a full-height box
    // whose sides are parallel planes.
    {
        auto box = BRepPrimAPI_MakeBox(20, 10, 10).Shape();
        auto side1 = planeFace(box, gp_Pnt(0, 0, 0), gp::DY());
        auto side2 = planeFace(box, gp_Pnt(0, 10, 0), gp::DY());
        auto center = planeFace(box, gp_Pnt(0, 0, 10), gp::DZ());
        auto round = solve(box, *side1, *center, *side2);
        // Edge-fillet sensitivity: OCCT refuses the exact half-width radius and accepts it only
        // shrunk enough to leave a sliver of the center face.
        std::string sweep;
        for (double scale : {1.0, 1 - 1e-12, 1 - 1e-9, 1 - 1e-7}) {
            auto trial = round;
            trial.radius = round.radius * scale;
            auto r = fillet(box, trial);
            char line[96];
            std::snprintf(line, sizeof line, "%sR*(1-%.0e) %s", sweep.empty() ? "" : "; ",
                          1 - scale, r ? "built" : "refused");
            sweep += line;
        }
        report("full_round_edge_fillet_sensitivity", false,
               "Not exact: " + sweep + " (a built result keeps a sliver of the center face)");
        auto result =
            round.refusal.empty() ? construct(box, *side1, *center, *side2, round) : std::nullopt;
        const double expected = 20 * (50 + pi * 25 / 2);
        char detail[160];
        std::snprintf(detail, sizeof detail, "R = %.6f mm, volume %.6f mm3, analytical %.6f mm3",
                      round.radius, result ? volume(*result) : 0.0, expected);
        expect("full_round_box", result && std::abs(volume(*result) - expected) < 1e-6,
               round.refusal.empty() ? detail : round.refusal);
    }
    ribProbe("full_round_parallel_rib", 10, 10, 20, 0, false);
    ribProbe("full_round_drafted_rib", 10 + 2 * 20 * std::tan(5 * pi / 180), 10, 20, 0, false);
    ribProbe("full_round_asymmetric_rib", 10 + 20 * std::tan(8 * pi / 180), 10, 20,
             -10 * std::tan(8 * pi / 180), false);
    ribProbe("full_round_rib_into_wall", 10, 10, 20, 0, true);
    adjacentFaceFillet();
    boundaryProbes();
    std::printf("%s: %d failing probe(s) of the promotable set\n", failures ? "FAIL" : "PASS",
                failures);
    return failures ? 1 : 0;
}
