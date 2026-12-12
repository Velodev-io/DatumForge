#include "Loft.hpp"
#include "LoftSkin.hpp"
#include "ModelingProfiles.hpp"
#include "SpatialCurve.hpp"
#include "SupportReferences.hpp"
#include <BRepAdaptor_CompCurve.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepFill_CompatibleWires.hxx>
#include <BRepGProp.hxx>
#include <BRepLib.hxx>
#include <BRepLib_FindSurface.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepOffset_MakeOffset.hxx>
#include <BRepTools.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GProp_GProps.hxx>
#include <GeomAPI_ProjectPointOnCurve.hxx>
#include <GeomConvert_ApproxCurve.hxx>
#include <GeomConvert_CompCurveToBSplineCurve.hxx>
#include <Geom_Circle.hxx>
#include <Geom_Plane.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <Precision.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_SequenceOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Solid.hxx>
#include <functional>
#include <gp_Circ.hxx>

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

gp_Pnt centroid(const TopoDS_Wire &wire) {
    GProp_GProps props;
    BRepGProp::LinearProperties(wire, props);
    return props.CentreOfMass();
}

gp_Dir sectionNormal(const TopoDS_Wire &wire) {
    BRepLib_FindSurface find(wire, 1e-6, true);
    check(find.Found(), "InvalidGeometry", "Loft end conditions need planar end sections");
    auto plane = Handle(Geom_Plane)::DownCast(find.Surface());
    check(!plane.IsNull(), "InvalidGeometry", "Loft end conditions need planar end sections");
    return plane->Pln().Axis().Direction();
}

gp_Vec resolveDirection(const Context &context, const QCborMap &dirMap) {
    auto ref = domain::GeometryReference::parse(dirMap.value("reference").toMap());
    gp_Vec dir(1, 0, 0);
    if (ref.role == "Edge" || ref.role == "Line" || ref.role == "Curve") {
        auto c = context.references.curve(ref);
        gp_Pnt p;
        c.curve->D1(c.first, p, dir);
    } else if (ref.role == "Plane" || ref.role == "Face") {
        auto frame = context.references.plane(ref);
        dir = vector(frame.u).Crossed(vector(frame.v));
    } else {
        dir = vector(context.references.axis(ref).direction);
    }
    check(dir.Magnitude() > 1e-12, "InvalidGeometry", "Loft end direction is degenerate");
    if (dirMap.value("reverse").toBool())
        dir.Reverse();
    return dir.Normalized();
}

// Start or end condition of one chain of section wires.
struct EndSpec {
    QString mode = "None";
    gp_Vec direction;
    double length = 1;
};

skin::End endFor(const EndSpec &spec, const std::vector<TopoDS_Wire> &wires, bool atStart) {
    skin::End result;
    if (spec.mode == "None")
        return result;
    check(spec.mode != "TangentToFace", "UnsupportedOperation",
          "Loft tangency to adjacent faces is unavailable: it needs the faces each section edge "
          "borders, which loft sections do not carry");
    double chord = 0;
    for (size_t k = 1; k < wires.size(); ++k)
        chord += centroid(wires[k]).Distance(centroid(wires[k - 1]));
    const auto &here = atStart ? wires.front() : wires.back();
    const auto &next = atStart ? wires[1] : wires[wires.size() - 2];
    gp_Vec forward(centroid(atStart ? here : next), centroid(atStart ? next : here));
    gp_Vec normal(sectionNormal(here));
    if (normal.Dot(forward) < 0)
        normal.Reverse();
    gp_Vec direction = normal;
    if (spec.mode == "DirectionVector") {
        direction = spec.direction;
        check(std::abs(direction.Dot(normal)) > 1e-6, "InvalidGeometry",
              "Loft end direction lies in the section plane");
    }
    result.active = true;
    result.tangent = direction.Normalized() * (chord * spec.length);
    return result;
}

struct Region {
    TopoDS_Wire outer;
    std::vector<TopoDS_Wire> holes;
};

// Pairs items of `next` with items of `previous` by their offsets from the section centroid.
template <class Item>
std::vector<Item> matched(const std::vector<Item> &previous, gp_Pnt previousCentre,
                          const std::vector<Item> &next, gp_Pnt nextCentre,
                          const std::function<gp_Pnt(const Item &)> &centreOf) {
    std::vector<Item> result;
    std::vector<bool> used(next.size(), false);
    for (const auto &item : previous) {
        gp_Vec offset(previousCentre, centreOf(item));
        size_t best = next.size();
        double distance = 1e300;
        for (size_t i = 0; i < next.size(); ++i) {
            if (used[i])
                continue;
            const double d = (gp_Vec(nextCentre, centreOf(next[i])) - offset).Magnitude();
            if (d < distance) {
                distance = d;
                best = i;
            }
        }
        used[best] = true;
        result.push_back(next[best]);
    }
    return result;
}

Handle(Geom_BSplineCurve) guideCurve(const TopoDS_Wire &wire) {
    GeomConvert_CompCurveToBSplineCurve join;
    for (const auto &edge : skin::edges(wire)) {
        double first, last;
        auto curve = BRep_Tool::Curve(edge, first, last);
        check(!curve.IsNull(), "InvalidGeometry", "Loft guide has no exact curve");
        Handle(Geom_TrimmedCurve) trimmed = new Geom_TrimmedCurve(curve, first, last);
        if (edge.Orientation() == TopAbs_REVERSED)
            trimmed->Reverse();
        check(join.Add(trimmed, 1e-6, false, true), "InvalidGeometry",
              "Loft guide curves must form one connected chain");
    }
    auto result = join.BSplineCurve();
    if (result->IsRational()) {
        GeomConvert_ApproxCurve approx(result, Precision::Confusion(), GeomAbs_C2, 64, 9);
        check(approx.HasResult() && approx.MaxError() <= 10 * Precision::Confusion(),
              "InvalidGeometry", "Loft guide curve could not be represented");
        result = approx.Curve();
    }
    return result;
}

// Lofts one chain of corresponding section wires.
TopoDS_Shape loftChain(std::vector<TopoDS_Wire> wires,
                       const std::vector<std::vector<double>> &connectors, // [connector][section]
                       const std::vector<Handle(Geom_BSplineCurve)> &guides, const EndSpec &first,
                       const EndSpec &last, bool solid) {
    const size_t sections = wires.size();
    const bool closed = BRep_Tool::IsClosed(wires.front());
    std::vector<std::vector<double>> fractions(sections);
    std::vector<std::vector<double>> guideParameters(guides.size());
    std::vector<gp_Pnt> guidePoints;
    if (!connectors.empty() || !guides.empty()) {
        check(closed, "UnsupportedOperation",
              "Loft connectors and guides require closed section wires");
        // One sense of traversal, so that connector vertices correspond.
        const auto reference = skin::traversalNormal(wires.front());
        std::vector<bool> flipped(sections, false);
        for (size_t k = 1; k < sections; ++k)
            if (skin::traversalNormal(wires[k]).Dot(reference) < 0) {
                wires[k].Reverse();
                flipped[k] = true;
            }
        for (const auto &connector : connectors)
            for (size_t k = 0; k < sections; ++k)
                fractions[k].push_back(flipped[k] ? std::fmod(1.0 - connector[k], 1.0)
                                                  : connector[k]);
        // Without connectors the first guide's pierce point starts every section.
        for (size_t g = 0; g < guides.size(); ++g) {
            BRepBuilderAPI_MakeEdge guideEdge(guides[g]);
            for (size_t k = 0; k < sections; ++k) {
                BRepExtrema_DistShapeShape distance(guideEdge.Edge(), wires[k]);
                check(distance.IsDone() && distance.NbSolution() > 0 && distance.Value() <= 1e-4,
                      "InvalidGeometry", "A loft guide does not pass through every section");
                const auto point = distance.PointOnShape2(1);
                fractions[k].push_back(skin::fraction(wires[k], point, 1e-4));
                GeomAPI_ProjectPointOnCurve projection(point, guides[g]);
                check(projection.NbPoints() > 0, "InvalidGeometry",
                      "A loft guide does not pass through every section");
                guideParameters[g].push_back(projection.LowerDistanceParameter());
                if (k == 0)
                    guidePoints.push_back(point);
            }
        }
        for (size_t k = 0; k < sections; ++k)
            wires[k] = skin::split(wires[k], fractions[k]);
        wires = skin::equalize(wires, fractions);
    }
    const auto start = endFor(first, wires, true);
    const auto end = endFor(last, wires, false);
    if (!start.active && !end.active && guides.empty()) {
        BRepOffsetAPI_ThruSections thru(solid, false, 1e-6);
        if (!connectors.empty())
            thru.CheckCompatibility(false);
        for (const auto &w : wires)
            thru.AddWire(w);
        thru.Build();
        check(thru.IsDone(), "InvalidGeometry", "Through-sections loft failed");
        return thru.Shape();
    }
    if (connectors.empty() && guides.empty()) {
        TopTools_SequenceOfShape sequence;
        for (const auto &w : wires)
            sequence.Append(w);
        BRepFill_CompatibleWires compatible(sequence);
        compatible.Perform();
        check(compatible.IsDone(), "InvalidGeometry", "Loft sections could not be matched");
        wires.clear();
        for (int i = 1; i <= compatible.Shape().Length(); ++i)
            wires.push_back(TopoDS::Wire(compatible.Shape().Value(i)));
    }
    std::vector<skin::Guide> skinGuides;
    for (size_t g = 0; g < guides.size(); ++g) {
        skin::Guide guide;
        guide.curve = guides[g];
        guide.parameters = guideParameters[g];
        // The section vertex at the guide's pierce point, the same index on every section.
        int vertex = -1;
        for (size_t k = 0; k < sections; ++k) {
            auto list = skin::edges(wires[k]);
            int best = -1;
            double distance = 1e300;
            for (size_t i = 0; i < list.size(); ++i) {
                auto [a, b] = std::pair{TopoDS_Vertex(), TopoDS_Vertex()};
                TopExp::Vertices(list[i], a, b, true);
                const double d =
                    BRep_Tool::Pnt(a).Distance(guide.curve->Value(guide.parameters[k]));
                if (d < distance) {
                    distance = d;
                    best = int(i);
                }
            }
            check(distance <= 1e-4 && (vertex < 0 || vertex == best), "InvalidGeometry",
                  "A loft guide does not meet corresponding section points");
            vertex = best;
        }
        guide.vertex = vertex;
        skinGuides.push_back(guide);
    }
    return skin::skin(wires, start, end, skinGuides, solid);
}

} // namespace

TopoDS_Shape loft(const TopoDS_Shape & /*target*/, const QCborMap &intent, const Context &context,
                  kernel::Part &part, QString owner) {
    try {
        auto output = intent.value("output").toString();
        auto sectionsArr = intent.value("sections").toArray();
        auto guidesArr = intent.value("guides").toArray();
        auto thinObj = intent.value("thin").toMap();
        auto thinMode = thinObj.value("mode").toString();
        auto connArr = intent.value("connectors").toArray();
        const bool centerline = !intent.value("centerline").isNull();
        const bool isSolid = output == "Solid";
        auto spec = [&](QString prefix) {
            EndSpec result;
            result.mode = intent.value(prefix + "_condition").toString();
            if (intent.contains(prefix + "_length"))
                result.length = intent.value(prefix + "_length").toDouble();
            if (result.mode == "DirectionVector")
                result.direction =
                    resolveDirection(context, intent.value(prefix + "_direction").toMap());
            return result;
        };
        const auto first = spec("start"), last = spec("end");

        // Sections as regions (outer boundary and holes), or one open wire each.
        std::vector<std::vector<Region>> regions;
        for (qsizetype s = 0; s < sectionsArr.size(); ++s) {
            auto secMap = sectionsArr[s].toMap();
            auto sketchId = secMap.value("sketch").toString();
            check(context.references.sketches.contains(sketchId), "ReferenceMissing",
                  "Loft section sketch is missing");
            const auto &sk = context.references.sketches.value(sketchId);
            auto prof = modelingProfile(sk, secMap, sketch::fields({{"mode", "Solid"}}));
            std::vector<Region> section;
            for (TopExp_Explorer f(prof.shape, TopAbs_FACE); f.More(); f.Next()) {
                const auto face = TopoDS::Face(f.Current());
                Region region;
                region.outer = BRepTools::OuterWire(face);
                for (TopExp_Explorer w(face, TopAbs_WIRE); w.More(); w.Next())
                    if (!w.Current().IsSame(region.outer))
                        region.holes.push_back(TopoDS::Wire(w.Current()));
                section.push_back(region);
            }
            if (section.empty()) {
                TopTools_IndexedMapOfShape wires;
                TopExp::MapShapes(prof.shape, TopAbs_WIRE, wires);
                check(wires.Extent() == 1, "UnsupportedOperation",
                      "An open loft section must be one connected chain");
                section.push_back({TopoDS::Wire(wires(1)), {}});
            }
            regions.push_back(section);
        }
        const bool simple = std::all_of(regions.begin(), regions.end(), [](const auto &section) {
            return section.size() == 1 && section.front().holes.empty();
        });

        TopoDS_Shape tool;
        if (centerline) {
            check(simple, "UnsupportedOperation",
                  "Centerline lofts need one boundary per section: OCCT's pipe shell sweeps "
                  "single wires");
            check(first.mode == "None" && last.mode == "None", "UnsupportedOperation",
                  "Centerline lofts have no end conditions: OCCT's pipe shell offers no end "
                  "tangency");
            check(guidesArr.size() <= 1, "UnsupportedOperation",
                  "A centerline loft takes one guide: OCCT's pipe shell has one auxiliary spine");
            check(connArr.isEmpty(), "UnsupportedOperation",
                  "Centerline lofts place sections along the centerline without connectors");
            auto clObj = intent.value("centerline").toMap();
            auto clRef = domain::GeometryReference::parse(clObj.value("reference").toMap());
            auto clWire = resolvePathWire(clRef, clObj.value("reverse").toBool(), context);
            BRepOffsetAPI_MakePipeShell pipeLoft(clWire);
            if (!guidesArr.isEmpty()) {
                auto gRef = domain::GeometryReference::parse(guidesArr[0].toMap());
                pipeLoft.SetMode(resolvePathWire(gRef, false, context), true, BRepFill_NoContact);
            } else {
                pipeLoft.SetMode(false);
            }
            for (const auto &section : regions)
                pipeLoft.Add(section.front().outer, false, false);
            pipeLoft.Build();
            check(pipeLoft.IsDone(), "InvalidGeometry", "Centerline guided loft failed");
            if (isSolid)
                check(pipeLoft.MakeSolid(), "InvalidGeometry", "Centerline loft make solid failed");
            tool = pipeLoft.Shape();
        } else {
            std::vector<std::vector<double>> connectors;
            for (auto value : connArr) {
                std::vector<double> parameters;
                for (auto point : value.toMap().value("points").toArray())
                    parameters.push_back(point.toMap().value("parameter").toDouble());
                connectors.push_back(parameters);
            }
            std::vector<Handle(Geom_BSplineCurve)> guides;
            for (auto value : guidesArr)
                guides.push_back(guideCurve(resolvePathWire(
                    domain::GeometryReference::parse(value.toMap()), false, context)));
            if (!simple) {
                check(isSolid, "UnsupportedOperation",
                      "Surface lofts take one boundary per section");
                check(guides.empty(), "UnsupportedOperation",
                      "Loft guides need one boundary per section");
                for (const auto &section : regions) {
                    check(section.size() == regions.front().size(), "InvalidGeometry",
                          "Every loft section needs the same number of regions");
                    check(connectors.empty() || section.size() == 1, "UnsupportedOperation",
                          "Loft connectors need one region per section");
                }
            }
            // Corresponding regions and holes, matched by offset from the section centre.
            auto centreOf = [](const std::vector<Region> &section) {
                gp_XYZ sum(0, 0, 0);
                for (const auto &region : section)
                    sum += centroid(region.outer).XYZ();
                return gp_Pnt(sum / double(section.size()));
            };
            std::vector<std::vector<Region>> ordered{regions.front()};
            for (size_t k = 1; k < regions.size(); ++k)
                ordered.push_back(matched<Region>(
                    ordered.back(), centreOf(ordered.back()), regions[k], centreOf(regions[k]),
                    [](const Region &r) { return centroid(r.outer); }));
            TopoDS_Shape holes;
            for (size_t r = 0; r < ordered.front().size(); ++r) {
                std::vector<TopoDS_Wire> outer;
                for (const auto &section : ordered)
                    outer.push_back(section[r].outer);
                auto body = loftChain(outer, connectors, guides, first, last, isSolid);
                tool = tool.IsNull() ? body : BRepAlgoAPI_Fuse(tool, body).Shape();
                std::vector<std::vector<TopoDS_Wire>> holeSets{ordered.front()[r].holes};
                for (size_t k = 1; k < ordered.size(); ++k) {
                    check(ordered[k][r].holes.size() == holeSets.front().size(), "InvalidGeometry",
                          "Corresponding loft regions need the same number of holes");
                    holeSets.push_back(
                        matched<TopoDS_Wire>(holeSets.back(), centroid(ordered[k - 1][r].outer),
                                             ordered[k][r].holes, centroid(ordered[k][r].outer),
                                             [](const TopoDS_Wire &w) { return centroid(w); }));
                }
                for (size_t h = 0; h < holeSets.front().size(); ++h) {
                    std::vector<TopoDS_Wire> hole;
                    for (const auto &set : holeSets)
                        hole.push_back(set[h]);
                    auto cutter = loftChain(hole, {}, {}, first, last, true);
                    holes = holes.IsNull() ? cutter : BRepAlgoAPI_Fuse(holes, cutter).Shape();
                }
            }
            if (!holes.IsNull()) {
                BRepAlgoAPI_Cut cut(tool, holes);
                check(cut.IsDone() && !cut.HasErrors(), "InvalidGeometry",
                      "Loft hole subtraction failed");
                tool = cut.Shape();
            }
        }

        if (output == "Solid") {
            for (TopExp_Explorer solid(tool, TopAbs_SOLID); solid.More(); solid.Next()) {
                auto s = TopoDS::Solid(solid.Current());
                BRepLib::OrientClosedSolid(s);
            }
        }

        check(!tool.IsNull() && BRepCheck_Analyzer(tool, true).IsValid(), "InvalidGeometry",
              "Resulting loft shape is invalid");

        if (output == "Solid" && thinMode != "Solid") {
            double inside = 0.0, outside = 0.0;
            if (thinMode == "OneDirection") {
                const double thickness = thinObj.value("thickness").toDouble() * mm;
                if (thinObj.value("reverse").toBool())
                    outside = thickness;
                else
                    inside = thickness;
            } else if (thinMode == "Midplane") {
                inside = outside = thinObj.value("thickness").toDouble() * mm / 2.0;
            } else {
                inside = thinObj.value("thickness1").toDouble() * mm;
                outside = thinObj.value("thickness2").toDouble() * mm;
            }
            auto offset = [&](double distance) {
                if (distance == 0.0)
                    return tool;
                BRepOffset_MakeOffset maker;
                maker.Initialize(tool, distance, 1e-7, BRepOffset_Skin, false, false,
                                 GeomAbs_Intersection);
                maker.MakeOffsetShape();
                check(maker.IsDone(), "InvalidGeometry", "Thin loft offset failed");
                kernel::validateShape(maker.Shape());
                check(kernel::shapeVolume(maker.Shape()) > 0, "InvalidGeometry",
                      "Thin loft offset did not produce a solid");
                return maker.Shape();
            };
            const auto outer = offset(outside);
            const auto inner = offset(-inside);
            BRepAlgoAPI_Cut wall(outer, inner);
            check(wall.IsDone() && !wall.HasErrors(), "InvalidGeometry",
                  "Thin loft wall subtraction failed");
            tool = wall.Shape();
            kernel::validateShape(tool);
            const double volume = kernel::shapeVolume(tool);
            check(volume > 0 && volume < kernel::shapeVolume(outer) - 1e-9, "InvalidGeometry",
                  "Thin loft did not produce a hollow wall");
        }

        kernel::validateShape(tool);
        return tool;
    } catch (const Standard_Failure &e) {
        throw domain::Error("InvalidGeometry",
                            QString("Loft exact evaluation failed: ") + e.GetMessageString());
    }
}

} // namespace cad::geometry::modeling
