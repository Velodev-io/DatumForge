#include "LoftSkin.hpp"
#include "domain/Documents.hpp"
#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepLib.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRep_Tool.hxx>
#include <BSplCLib.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GProp_GProps.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <GeomAPI_ProjectPointOnCurve.hxx>
#include <GeomConvert.hxx>
#include <GeomConvert_ApproxCurve.hxx>
#include <GeomConvert_CompCurveToBSplineCurve.hxx>
#include <GeomFill_Profiler.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <Precision.hxx>
#include <TColStd_HArray1OfBoolean.hxx>
#include <TColStd_HArray1OfReal.hxx>
#include <TColgp_Array1OfVec.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <TColgp_HArray1OfPnt.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace cad::geometry::modeling::skin {
using domain::check;

std::vector<TopoDS_Edge> edges(const TopoDS_Wire &wire) {
    std::vector<TopoDS_Edge> result;
    for (BRepTools_WireExplorer it(wire); it.More(); it.Next())
        result.push_back(it.Current());
    return result;
}

namespace {

double length(const TopoDS_Edge &edge) {
    return GCPnts_AbscissaPoint::Length(BRepAdaptor_Curve(edge));
}

bool reversed(const TopoDS_Edge &edge) {
    return edge.Orientation() == TopAbs_REVERSED;
}

// Curve parameters at the traversal start and end of an edge.
std::pair<double, double> traversal(const TopoDS_Edge &edge) {
    double first, last;
    BRep_Tool::Range(edge, first, last);
    return reversed(edge) ? std::pair{last, first} : std::pair{first, last};
}

// Curve parameter at traversal distance `distance` from the traversal start.
double parameterAt(const TopoDS_Edge &edge, double distance) {
    BRepAdaptor_Curve curve(edge);
    auto [start, end] = traversal(edge);
    GCPnts_AbscissaPoint point(curve, reversed(edge) ? -distance : distance, start);
    check(point.IsDone(), "InvalidGeometry", "Loft section point could not be located");
    return point.Parameter();
}

// The piece of `edge` from curve parameter a to b, oriented in traversal order a -> b.
TopoDS_Edge piece(const TopoDS_Edge &edge, double a, double b) {
    double first, last;
    auto curve = BRep_Tool::Curve(edge, first, last);
    check(!curve.IsNull(), "InvalidGeometry", "Loft section edge has no exact curve");
    TopoDS_Edge result = BRepBuilderAPI_MakeEdge(curve, std::min(a, b), std::max(a, b)).Edge();
    if (a > b)
        result.Reverse();
    return result;
}

TopoDS_Wire wire(const std::vector<TopoDS_Edge> &list) {
    BRepBuilderAPI_MakeWire builder;
    for (const auto &edge : list)
        builder.Add(edge);
    check(builder.IsDone(), "InvalidGeometry", "Loft section wire could not be rebuilt");
    return builder.Wire();
}

double perimeter(const std::vector<TopoDS_Edge> &list) {
    double total = 0;
    for (const auto &edge : list)
        total += length(edge);
    return total;
}

// A section curve as a non-rational, non-periodic B-spline in traversal order. Conics and
// rational curves are approximated to Precision::Confusion(), as GeomFill_Profiler does for
// OCCT's own loft.
Handle(Geom_BSplineCurve) sectionCurve(const TopoDS_Edge &edge) {
    double first, last;
    auto curve = BRep_Tool::Curve(edge, first, last);
    check(!curve.IsNull(), "InvalidGeometry", "Loft section edge has no exact curve");
    Handle(Geom_Curve) trimmed = new Geom_TrimmedCurve(curve, first, last);
    auto result = GeomConvert::CurveToBSplineCurve(trimmed);
    if (result->IsPeriodic())
        result->SetNotPeriodic();
    if (result->IsRational()) {
        GeomConvert_ApproxCurve approx(trimmed, Precision::Confusion(), GeomAbs_C2, 64, 9);
        check(approx.HasResult() && approx.MaxError() <= 10 * Precision::Confusion(),
              "InvalidGeometry", "Loft section curve could not be represented");
        result = approx.Curve();
    }
    if (reversed(edge))
        result->Reverse();
    return result;
}

Handle(Geom_BSplineCurve) copy(const Handle(Geom_BSplineCurve) & curve) {
    return Handle(Geom_BSplineCurve)::DownCast(curve->Copy());
}

// The curve with its knots mapped affinely onto [u1, u2].
Handle(Geom_BSplineCurve)
    reparametrized(const Handle(Geom_BSplineCurve) & curve, double u1, double u2) {
    auto result = copy(curve);
    TColStd_Array1OfReal knots(1, result->NbKnots());
    result->Knots(knots);
    BSplCLib::Reparametrize(u1, u2, knots);
    result->SetKnots(knots);
    return result;
}

// Greville abscissae of a B-spline's poles, normalized to [0, 1].
std::vector<double> greville(const Handle(Geom_BSplineCurve) & curve) {
    const auto &flat = curve->KnotSequence();
    const int degree = curve->Degree();
    const double a = flat.Value(flat.Lower()), b = flat.Value(flat.Upper());
    std::vector<double> result;
    for (int i = 1; i <= curve->NbPoles(); ++i) {
        double sum = 0;
        for (int j = 1; j <= degree; ++j)
            sum += flat.Value(flat.Lower() + i - 1 + j);
        result.push_back(degree > 0 ? (sum / degree - a) / (b - a) : (i - 1.0) / curve->NbPoles());
    }
    return result;
}

// Common degree and knots for curves sharing one parameter range.
std::vector<Handle(Geom_BSplineCurve)>
compatible(const std::vector<Handle(Geom_BSplineCurve)> &in) {
    GeomFill_Profiler profiler;
    for (const auto &curve : in)
        profiler.AddCurve(curve);
    profiler.Perform(Precision::PConfusion());
    TColStd_Array1OfReal knots(1, profiler.NbKnots());
    TColStd_Array1OfInteger mults(1, profiler.NbKnots());
    profiler.KnotsAndMults(knots, mults);
    std::vector<Handle(Geom_BSplineCurve)> out;
    for (int index = 1; index <= int(in.size()); ++index) {
        TColgp_Array1OfPnt poles(1, profiler.NbPoles());
        profiler.Poles(index, poles);
        out.push_back(new Geom_BSplineCurve(poles, knots, mults, profiler.Degree()));
    }
    return out;
}

} // namespace

Handle(Geom_BSplineCurve) chain(const TopoDS_Wire &wire) {
    GeomConvert_CompCurveToBSplineCurve join;
    for (const auto &edge : edges(wire)) {
        double first, last;
        auto curve = BRep_Tool::Curve(edge, first, last);
        check(!curve.IsNull(), "InvalidGeometry", "Guide has no exact curve");
        Handle(Geom_TrimmedCurve) trimmed = new Geom_TrimmedCurve(curve, first, last);
        if (edge.Orientation() == TopAbs_REVERSED)
            trimmed->Reverse();
        check(join.Add(trimmed, 1e-6, false, true), "InvalidGeometry",
              "Guide curves must form one connected chain");
    }
    auto result = join.BSplineCurve();
    if (result->IsRational()) {
        GeomConvert_ApproxCurve approx(result, Precision::Confusion(), GeomAbs_C2, 64, 9);
        check(approx.HasResult() && approx.MaxError() <= 10 * Precision::Confusion(),
              "InvalidGeometry", "Guide curve could not be represented");
        result = approx.Curve();
    }
    return result;
}

double fraction(const TopoDS_Wire &closed, const gp_Pnt &point, double tolerance) {
    auto list = edges(closed);
    const double total = perimeter(list);
    check(total > Precision::Confusion(), "InvalidGeometry", "Loft section has zero perimeter");
    double best = 1e300, at = 0, walked = 0;
    for (const auto &edge : list) {
        double first, last;
        auto curve = BRep_Tool::Curve(edge, first, last);
        GeomAPI_ProjectPointOnCurve projection(point, curve, first, last);
        double distance = 1e300, parameter = first;
        if (projection.NbPoints() > 0) {
            distance = projection.LowerDistance();
            parameter = projection.LowerDistanceParameter();
        }
        for (double end : {first, last}) {
            const double d = curve->Value(end).Distance(point);
            if (d < distance) {
                distance = d;
                parameter = end;
            }
        }
        if (distance < best) {
            best = distance;
            auto [start, finish] = traversal(edge);
            (void)finish;
            BRepAdaptor_Curve adaptor(edge);
            at = walked + std::abs(GCPnts_AbscissaPoint::Length(adaptor, std::min(start, parameter),
                                                                std::max(start, parameter)));
        }
        walked += length(edge);
    }
    check(best <= tolerance, "InvalidGeometry",
          "A loft guide or connector does not pass through every section");
    const double result = at / total;
    return result >= 1 - 1e-12 ? 0.0 : result;
}

TopoDS_Wire split(const TopoDS_Wire &closed, const std::vector<double> &fractions) {
    check(BRep_Tool::IsClosed(closed), "UnsupportedOperation",
          "Loft connectors and guides require closed section wires");
    check(!fractions.empty(), "InvalidInput", "Loft section split needs a start");
    auto list = edges(closed);
    const double total = perimeter(list);
    check(total > Precision::Confusion(), "InvalidGeometry", "Loft section has zero perimeter");
    const double snap = std::max(1e-9 * total, Precision::Confusion());
    std::vector<double> cuts;
    for (double f : fractions)
        cuts.push_back(std::fmod(std::fmod(f, 1.0) + 1.0, 1.0) * total);
    const double start = cuts.front();

    std::vector<TopoDS_Edge> pieces;
    std::vector<double> starts;
    double first, last;
    auto curve = BRep_Tool::Curve(list.front(), first, last);
    if (list.size() == 1 && curve->IsPeriodic()) {
        // One periodic edge (a circle or closed periodic spline): pieces run between the cuts.
        const auto &edge = list.front();
        std::vector<double> sorted = cuts;
        std::sort(sorted.begin(), sorted.end());
        sorted.erase(std::unique(sorted.begin(), sorted.end(),
                                 [&](double a, double b) { return std::abs(a - b) <= snap; }),
                     sorted.end());
        const double period = curve->Period() * (reversed(edge) ? -1 : 1);
        std::vector<double> at;
        for (double cut : sorted)
            at.push_back(parameterAt(edge, cut));
        for (size_t i = 0; i < at.size(); ++i) {
            const double from = at[i];
            const double to = i + 1 < at.size() ? at[i + 1] : at.front() + period;
            pieces.push_back(piece(edge, from, to));
            starts.push_back(sorted[i]);
        }
    } else {
        double walked = 0;
        for (const auto &edge : list) {
            const double size = length(edge);
            std::vector<double> inside;
            for (double cut : cuts)
                if (cut > walked + snap && cut < walked + size - snap)
                    inside.push_back(cut - walked);
            std::sort(inside.begin(), inside.end());
            inside.erase(std::unique(inside.begin(), inside.end(),
                                     [&](double a, double b) { return std::abs(a - b) <= snap; }),
                         inside.end());
            auto [from, to] = traversal(edge);
            double previous = from, previousDistance = 0;
            for (double distance : inside) {
                const double at = parameterAt(edge, distance);
                pieces.push_back(piece(edge, previous, at));
                starts.push_back(walked + previousDistance);
                previous = at;
                previousDistance = distance;
            }
            pieces.push_back(inside.empty() ? edge : piece(edge, previous, to));
            starts.push_back(walked + previousDistance);
            walked += size;
        }
    }
    // Rotate so the wire starts at the first cut (or the vertex it snapped to).
    size_t first0 = 0;
    double best = 1e300;
    for (size_t i = 0; i < starts.size(); ++i) {
        const double d = std::min(std::abs(starts[i] - start), std::abs(starts[i] + total - start));
        if (d < best) {
            best = d;
            first0 = i;
        }
    }
    check(best <= 1e-6 * total + snap, "InvalidGeometry", "Loft section start could not be placed");
    std::rotate(pieces.begin(), pieces.begin() + long(first0), pieces.end());
    auto result = wire(pieces);
    check(BRep_Tool::IsClosed(result), "InvalidGeometry",
          "Loft connector split failed to close the section wire");
    return result;
}

std::vector<TopoDS_Wire> equalize(const std::vector<TopoDS_Wire> &wires,
                                  const std::vector<std::vector<double>> &fractions) {
    const size_t sections = wires.size();
    check(fractions.size() == sections, "InvalidInput", "Every loft section needs its connectors");
    const size_t count = fractions.front().size();
    // Span boundaries per section, measured from connector 0 (the wire start).
    std::vector<std::vector<double>> bounds(sections);
    std::vector<size_t> order(count);
    std::iota(order.begin(), order.end(), 0);
    auto relative = [&](size_t k, size_t c) {
        return std::fmod(fractions[k][c] - fractions[k][0] + 2.0, 1.0);
    };
    std::sort(order.begin(), order.end(),
              [&](size_t a, size_t b) { return relative(0, a) < relative(0, b); });
    for (size_t k = 0; k < sections; ++k) {
        check(fractions[k].size() == count, "InvalidInput",
              "Every loft section needs the same connectors");
        double previous = -1;
        for (size_t c : order) {
            const double r = relative(k, c);
            check(r > previous + 1e-9 || (c == 0 && previous < 0), "InvalidInput",
                  "Loft connectors and guides must keep one order on every section");
            previous = r;
            bounds[k].push_back(r);
        }
    }
    std::vector<std::vector<std::vector<TopoDS_Edge>>> spans(sections);
    std::vector<size_t> target(count, 0);
    for (size_t k = 0; k < sections; ++k) {
        auto list = edges(wires[k]);
        const double total = perimeter(list);
        spans[k].assign(count, {});
        double walked = 0;
        for (const auto &edge : list) {
            const double at = walked / total + 1e-9;
            size_t span = 0;
            while (span + 1 < count && at >= bounds[k][span + 1])
                ++span;
            spans[k][span].push_back(edge);
            walked += length(edge);
        }
        for (size_t j = 0; j < count; ++j) {
            check(!spans[k][j].empty(), "InvalidGeometry",
                  "Two loft connectors or guides meet at one section point");
            target[j] = std::max(target[j], spans[k][j].size());
        }
    }
    std::vector<TopoDS_Wire> result;
    for (size_t k = 0; k < sections; ++k) {
        std::vector<TopoDS_Edge> all;
        for (size_t j = 0; j < count; ++j) {
            auto &span = spans[k][j];
            while (span.size() < target[j]) {
                auto longest = std::max_element(span.begin(), span.end(),
                                                [](const TopoDS_Edge &a, const TopoDS_Edge &b) {
                                                    return length(a) < length(b);
                                                });
                const auto edge = *longest;
                auto [from, to] = traversal(edge);
                const double middle = parameterAt(edge, length(edge) / 2);
                auto at = span.erase(longest);
                at = span.insert(at, piece(edge, middle, to));
                span.insert(at, piece(edge, from, middle));
            }
            all.insert(all.end(), span.begin(), span.end());
        }
        result.push_back(wire(all));
    }
    return result;
}

gp_Vec traversalNormal(const TopoDS_Wire &closed) {
    std::vector<gp_Pnt> points;
    for (const auto &edge : edges(closed)) {
        auto [from, to] = traversal(edge);
        BRepAdaptor_Curve curve(edge);
        for (int i = 0; i < 16; ++i)
            points.push_back(curve.Value(from + (to - from) * i / 16.0));
    }
    gp_XYZ centre(0, 0, 0);
    for (const auto &p : points)
        centre += p.XYZ();
    centre /= double(points.size());
    gp_XYZ normal(0, 0, 0);
    for (size_t i = 0; i < points.size(); ++i)
        normal +=
            (points[i].XYZ() - centre).Crossed(points[(i + 1) % points.size()].XYZ() - centre);
    return gp_Vec(normal);
}

std::vector<double> parameters(const std::vector<TopoDS_Wire> &wires) {
    std::vector<gp_Pnt> centres;
    for (const auto &w : wires) {
        GProp_GProps props;
        BRepGProp::LinearProperties(w, props);
        centres.push_back(props.CentreOfMass());
    }
    std::vector<double> result{0};
    for (size_t k = 1; k < centres.size(); ++k)
        result.push_back(result.back() + centres[k].Distance(centres[k - 1]));
    check(result.back() > Precision::Confusion(), "InvalidGeometry",
          "Loft sections must not share one centroid");
    for (auto &value : result)
        value /= result.back();
    for (size_t k = 1; k < result.size(); ++k)
        check(result[k] > result[k - 1] + 1e-9, "InvalidGeometry",
              "Consecutive loft sections must not share one centroid");
    return result;
}

TopoDS_Shape skin(const std::vector<TopoDS_Wire> &wires, const End &start, const End &end,
                  const std::vector<Guide> &guides, bool solid) {
    const int sections = int(wires.size());
    check(sections >= 2, "InvalidInput", "Loft requires at least two sections");
    std::vector<std::vector<TopoDS_Edge>> sectionEdges;
    for (const auto &w : wires)
        sectionEdges.push_back(edges(w));
    const int count = int(sectionEdges.front().size());
    for (const auto &list : sectionEdges)
        check(int(list.size()) == count, "InvalidGeometry",
              "Loft sections need matching edge counts");
    const bool closed = BRep_Tool::IsClosed(wires.front());
    const auto v = parameters(wires);

    auto interpolate = [&](const std::vector<gp_Pnt> &points) {
        Handle(TColgp_HArray1OfPnt) poles = new TColgp_HArray1OfPnt(1, sections);
        Handle(TColStd_HArray1OfReal) at = new TColStd_HArray1OfReal(1, sections);
        for (int k = 0; k < sections; ++k) {
            poles->SetValue(k + 1, points[size_t(k)]);
            at->SetValue(k + 1, v[size_t(k)]);
        }
        GeomAPI_Interpolate interpolation(poles, at, false, Precision::Confusion());
        if (start.active || end.active) {
            TColgp_Array1OfVec tangents(1, sections);
            Handle(TColStd_HArray1OfBoolean) flags = new TColStd_HArray1OfBoolean(1, sections);
            for (int k = 1; k <= sections; ++k) {
                tangents.SetValue(k, gp_Vec(0, 0, 0));
                flags->SetValue(k, false);
            }
            if (start.active) {
                tangents.SetValue(1, start.tangent);
                flags->SetValue(1, true);
            }
            if (end.active) {
                tangents.SetValue(sections, end.tangent);
                flags->SetValue(sections, true);
            }
            interpolation.Load(tangents, flags, false);
        }
        interpolation.Perform();
        check(interpolation.IsDone(), "InvalidGeometry", "Loft surface interpolation failed");
        return interpolation.Curve();
    };

    // Guides by section vertex, with each guide's parameter at every section.
    std::vector<const Guide *> byVertex(size_t(count + (closed ? 0 : 1)), nullptr);
    for (const auto &guide : guides) {
        check(guide.vertex >= 0 && guide.vertex < int(byVertex.size()), "InvalidGeometry",
              "Loft guide vertex is outside the section");
        check(!byVertex[size_t(guide.vertex)], "InvalidInput",
              "Two loft guides pass through one section point");
        check(int(guide.parameters.size()) == sections, "InvalidGeometry",
              "A loft guide needs a parameter on every section");
        const bool increasing = guide.parameters[1] > guide.parameters[0];
        for (int k = 1; k < sections; ++k)
            check((guide.parameters[size_t(k)] > guide.parameters[size_t(k - 1)]) == increasing &&
                      std::abs(guide.parameters[size_t(k)] - guide.parameters[size_t(k - 1)]) >
                          Precision::PConfusion(),
                  "InvalidGeometry", "A loft guide must pass through the sections in order");
        byVertex[size_t(guide.vertex)] = &guide;
    }
    auto guideSpan = [&](const Guide &guide, int span) {
        auto curve = copy(guide.curve);
        double a = guide.parameters[size_t(span)], b = guide.parameters[size_t(span + 1)];
        curve->Segment(std::min(a, b), std::max(a, b));
        if (a > b)
            curve->Reverse();
        return reparametrized(curve, v[size_t(span)], v[size_t(span + 1)]);
    };

    std::vector<TopoDS_Face> faces;
    for (int e = 0; e < count; ++e) {
        std::vector<Handle(Geom_BSplineCurve)> curves;
        for (int k = 0; k < sections; ++k)
            curves.push_back(sectionCurve(sectionEdges[size_t(k)][size_t(e)]));
        auto profile = compatible(curves);
        const int nu = profile.front()->NbPoles();
        TColStd_Array1OfReal uKnots(1, profile.front()->NbKnots());
        TColStd_Array1OfInteger uMults(1, profile.front()->NbKnots());
        profile.front()->Knots(uKnots);
        profile.front()->Multiplicities(uMults);
        const int uDegree = profile.front()->Degree();
        const auto s = greville(profile.front());

        std::vector<Handle(Geom_BSplineCurve)> rows;
        for (int i = 1; i <= nu; ++i) {
            std::vector<gp_Pnt> points;
            for (int k = 0; k < sections; ++k)
                points.push_back(profile[size_t(k)]->Pole(i));
            rows.push_back(interpolate(points));
        }
        const Guide *left = byVertex[size_t(e)];
        const Guide *right = byVertex[size_t(closed ? (e + 1) % count : e + 1)];
        const int spans = (left || right) ? sections - 1 : 1;
        for (int span = 0; span < spans; ++span) {
            std::vector<Handle(Geom_BSplineCurve)> patch;
            for (const auto &row : rows) {
                auto segment = copy(row);
                if (spans > 1 || left || right)
                    segment->Segment(v[size_t(span)], v[size_t(span + 1)]);
                patch.push_back(segment);
            }
            if (left || right) {
                // Guides replace the corner rows. The difference between a guide and the
                // interpolated corner row vanishes on every section, so spreading it across
                // the edge by the Greville fraction keeps every section exact.
                if (left)
                    patch.push_back(guideSpan(*left, span));
                if (right)
                    patch.push_back(guideSpan(*right, span));
                patch = compatible(patch);
                const int nv = patch.front()->NbPoles();
                std::vector<gp_Vec> dl(size_t(nv), gp_Vec(0, 0, 0)), dr = dl;
                size_t next = size_t(nu);
                if (left) {
                    for (int j = 1; j <= nv; ++j)
                        dl[size_t(j - 1)] = gp_Vec(patch.front()->Pole(j), patch[next]->Pole(j));
                    ++next;
                }
                if (right)
                    for (int j = 1; j <= nv; ++j)
                        dr[size_t(j - 1)] =
                            gp_Vec(patch[size_t(nu - 1)]->Pole(j), patch[next]->Pole(j));
                patch.resize(size_t(nu));
                for (int i = 0; i < nu; ++i)
                    for (int j = 1; j <= nv; ++j)
                        patch[size_t(i)]->SetPole(j, patch[size_t(i)]->Pole(j).Translated(
                                                         dl[size_t(j - 1)] * (1 - s[size_t(i)]) +
                                                         dr[size_t(j - 1)] * s[size_t(i)]));
            }
            const int nv = patch.front()->NbPoles();
            for (const auto &row : patch)
                check(row->NbPoles() == nv, "InvalidGeometry", "Loft rows are incompatible");
            TColgp_Array2OfPnt poles(1, nu, 1, nv);
            for (int i = 1; i <= nu; ++i)
                for (int j = 1; j <= nv; ++j)
                    poles.SetValue(i, j, patch[size_t(i - 1)]->Pole(j));
            TColStd_Array1OfReal vKnots(1, patch.front()->NbKnots());
            TColStd_Array1OfInteger vMults(1, patch.front()->NbKnots());
            patch.front()->Knots(vKnots);
            patch.front()->Multiplicities(vMults);
            Handle(Geom_BSplineSurface) surface = new Geom_BSplineSurface(
                poles, uKnots, vKnots, uMults, vMults, uDegree, patch.front()->Degree());
            BRepBuilderAPI_MakeFace face(surface, Precision::Confusion());
            check(face.IsDone(), "InvalidGeometry", "Loft face construction failed");
            faces.push_back(face.Face());
        }
    }

    BRepBuilderAPI_Sewing sewing(1e-4);
    for (const auto &face : faces)
        sewing.Add(face);
    if (solid) {
        for (const auto &w : {wires.front(), wires.back()}) {
            BRepBuilderAPI_MakeFace cap(w, true);
            check(cap.IsDone(), "InvalidGeometry", "Solid loft needs planar end sections");
            sewing.Add(cap.Face());
        }
    }
    sewing.Perform();
    auto sewn = sewing.SewedShape();
    check(!sewn.IsNull(), "InvalidGeometry", "Loft faces could not be joined");
    if (!solid)
        return sewn;
    TopoDS_Shell shell;
    int shells = 0;
    for (TopExp_Explorer it(sewn, TopAbs_SHELL); it.More(); it.Next(), ++shells)
        shell = TopoDS::Shell(it.Current());
    check(shells == 1 && BRep_Tool::IsClosed(shell), "InvalidGeometry",
          "Loft faces do not close a solid");
    BRepBuilderAPI_MakeSolid make(shell);
    check(make.IsDone(), "InvalidGeometry", "Loft solid construction failed");
    TopoDS_Solid result = make.Solid();
    BRepLib::OrientClosedSolid(result);
    check(BRepCheck_Analyzer(result, true).IsValid(), "InvalidGeometry",
          "Resulting loft shape is invalid");
    return result;
}

} // namespace cad::geometry::modeling::skin
