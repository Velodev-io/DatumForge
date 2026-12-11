#include "Convert.hpp"
#include <GeomAdaptor_Curve.hxx>
#include <GeomConvert.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <Standard_Failure.hxx>
#include <gp_Circ.hxx>
#include <numbers>
namespace cad::geometry {
sketch::Sketch convert(const model::Conversion &c, const sketch::Frame &target,
                       const SupportReferences &references) {
    c.map();
    target.validate();
    sketch::Sketch out;
    out.id = c.sketch;
    out.frame = target;
    auto identity = [&](QString role) {
        return QUuid::createUuidV5(QUuid(c.id), role.toUtf8()).toString(QUuid::WithoutBraces);
    };
    auto project = [&](gp_Pnt p) {
        auto delta = gp_Vec(kernelPoint(target.origin), p);
        double x = delta.Dot(vector(target.u)) / 1000 - c.center.x,
               y = delta.Dot(vector(target.v)) / 1000 - c.center.y;
        return sketch::Vec2{c.center.x + c.translation.x +
                                c.scale * (x * std::cos(c.angle) - y * std::sin(c.angle)),
                            c.center.y + c.translation.y +
                                c.scale * (x * std::sin(c.angle) + y * std::cos(c.angle))};
    };
    QSet<QString> ids;
    auto point = [&](gp_Pnt p, QString role) {
        domain::check(out.entities.size() < 256 && out.constraints.size() < 128, "ResourceLimit",
                      "Converted points exceed existing entity/variable bounds");
        auto id = identity(role);
        domain::check(!ids.contains(id), "InvalidInput", "Repeated conversion source identity");
        ids.insert(id);
        auto q = project(p);
        out.point(q, c.construction);
        out.entities.back().id = id;
        sketch::Constraint fixed;
        fixed.id = QUuid::createUuidV5(QUuid(id), "fixed").toString(QUuid::WithoutBraces);
        fixed.kind = "Fixed";
        fixed.a = id;
        fixed.value = q.x;
        fixed.second = q.y;
        out.constraints.push_back(fixed);
        return id;
    };
    // A circle in a plane parallel to the target projects to a circle of the scaled radius.
    // Its centre is Fixed and its size and angles are generated, read-only dimensions.
    gp_Dir normal(vector(target.u).Crossed(vector(target.v)));
    auto dimension = [&](QString curve, QString kind, double value) {
        domain::check(out.constraints.size() < 128, "ResourceLimit",
                      "Converted dimensions exceed existing variable bounds");
        sketch::Constraint d;
        d.id = QUuid::createUuidV5(QUuid(curve), kind.toLower().toUtf8())
                   .toString(QUuid::WithoutBraces);
        d.kind = kind;
        d.a = curve;
        d.value = value;
        out.constraints.push_back(d);
    };
    auto circular = [&](const GeomAdaptor_Curve &adaptor, QString key) {
        auto circle = adaptor.Circle();
        double lower = adaptor.FirstParameter(), upper = adaptor.LastParameter();
        auto center = point(circle.Location(), key + "/center");
        auto q = project(circle.Location());
        double radius = c.scale * circle.Radius() / 1000;
        bool full = upper - lower >= 2 * std::numbers::pi - 1e-9;
        sketch::Entity e;
        e.id = identity("curve/" + key);
        e.kind = full ? "Circle" : "Arc";
        e.construction = c.construction;
        e.a = center;
        e.radius = radius;
        if (full) {
            out.entities.push_back(e);
            dimension(e.id, "Diameter", 2 * radius);
            return;
        }
        // The arc runs counter-clockwise about the target normal from its start point.
        bool forward = circle.Axis().Direction().Dot(normal) > 0;
        auto first = project(adaptor.Value(forward ? lower : upper));
        e.start = std::atan2(first.y - q.y, first.x - q.x);
        e.sweep = upper - lower;
        out.entities.push_back(e);
        dimension(e.id, "Radius", radius);
        dimension(e.id, "StartAngle", e.start);
        dimension(e.id, "Sweep", e.sweep);
    };
    // A circle or ellipse in any plane projects to an ellipse: centre c and conjugate
    // semi-diameters u and v, p(t) = c + u cos t + v sin t in the source's parameter t. Its
    // major axis is at the t0 where |p(t) - c| is largest. Returns false, for the spline
    // path, when the projection is edge-on or has no distinct focus.
    auto elliptical = [&](const GeomAdaptor_Curve &adaptor, QString key) {
        gp_Pnt centre;
        gp_Vec first, second;
        if (adaptor.GetType() == GeomAbs_Circle) {
            auto circle = adaptor.Circle();
            centre = circle.Location();
            first = gp_Vec(circle.XAxis().Direction()) * circle.Radius();
            second = gp_Vec(circle.YAxis().Direction()) * circle.Radius();
        } else {
            auto ellipse = adaptor.Ellipse();
            centre = ellipse.Location();
            first = gp_Vec(ellipse.XAxis().Direction()) * ellipse.MajorRadius();
            second = gp_Vec(ellipse.YAxis().Direction()) * ellipse.MinorRadius();
        }
        auto q = project(centre), pu = project(centre.Translated(first)),
             pv = project(centre.Translated(second));
        sketch::Vec2 u{pu.x - q.x, pu.y - q.y}, v{pv.x - q.x, pv.y - q.y};
        double uu = u.x * u.x + u.y * u.y, vv = v.x * v.x + v.y * v.y, uv = u.x * v.x + u.y * v.y,
               cross = u.x * v.y - u.y * v.x;
        double t0 = std::atan2(2 * uv, uu - vv) / 2;
        auto at = [&](double t) {
            return sketch::Vec2{u.x * std::cos(t) + v.x * std::sin(t),
                                u.y * std::cos(t) + v.y * std::sin(t)};
        };
        auto axis = at(t0);
        double major = std::hypot(axis.x, axis.y), minor = std::abs(cross) / major;
        double focal = std::sqrt(std::max(0.0, major * major - minor * minor));
        if (minor <= 1e-9 || focal <= 1e-9)
            return false;
        double lower = adaptor.FirstParameter(), upper = adaptor.LastParameter();
        bool full = upper - lower >= 2 * std::numbers::pi - 1e-9;
        sketch::Entity e;
        e.id = identity("curve/" + key);
        e.kind = full ? "Ellipse" : "EllipticalArc";
        e.construction = c.construction;
        e.a = point(centre, key + "/center");
        // The focus on the major axis, as a world point that projects onto it.
        gp_Vec toFocus = (first * std::cos(t0) + second * std::sin(t0)) * (focal / major);
        e.b = point(centre.Translated(toFocus), key + "/focus");
        e.radius = minor;
        // The sketch parameter runs counter-clockwise from the major axis: t - t0 when the
        // projection keeps the source's sense, t0 - t when it reverses it.
        if (!full) {
            e.start = std::remainder(cross > 0 ? lower - t0 : t0 - upper, 2 * std::numbers::pi);
            e.sweep = upper - lower;
        }
        out.entities.push_back(e);
        dimension(e.id, "MinorRadius", minor);
        if (!full) {
            dimension(e.id, "StartAngle", e.start);
            dimension(e.id, "Sweep", e.sweep);
        }
        return true;
    };
    try {
        for (size_t slot = 0; slot < c.sources.size(); ++slot) {
            const auto &ref = c.sources[slot];
            if (ref.role == "Plane" || ref.role == "Axis") {
                // Version 5: an edge-on datum plane or an axis acts as a line. Its trace
                // in the target is a 100 mm segment centred on the point nearest the
                // target origin, named by its slot (or by the source when unnamed).
                domain::check(c.datumLines, "UnsupportedOperation",
                              "Converting a plane or an axis needs a version 5 conversion");
                auto key = c.slotIdentity ? "slot/" + QString::number(slot)
                                          : ref.role.toLower() + "/" + ref.object;
                gp_Pnt origin = kernelPoint(target.origin);
                gp_Pnt base;
                gp_Dir along;
                if (ref.role == "Plane") {
                    auto f = references.plane(ref);
                    gp_Dir n(vector(f.u).Crossed(vector(f.v)));
                    domain::check(std::abs(n.Dot(normal)) <= 1e-9, "InvalidGeometry",
                                  "Only a plane seen edge-on projects as a line");
                    along = normal.Crossed(n);
                    gp_Vec across = gp_Vec(along).Crossed(gp_Vec(normal));
                    double t = gp_Vec(origin, kernelPoint(f.origin)).Dot(gp_Vec(n)) /
                               across.Dot(gp_Vec(n));
                    base = origin.Translated(across * t);
                } else {
                    auto axis = references.axis(ref);
                    gp_Vec direction = vector(axis.direction);
                    direction -= gp_Vec(normal) * direction.Dot(gp_Vec(normal));
                    domain::check(direction.Magnitude() > 1e-9, "InvalidGeometry",
                                  "An axis normal to the sketch projects to a point");
                    along = gp_Dir(direction);
                    gp_Pnt p = kernelPoint(axis.origin);
                    p.Translate(gp_Vec(normal) * -gp_Vec(origin, p).Dot(gp_Vec(normal)));
                    base = p.Translated(gp_Vec(along) * gp_Vec(p, origin).Dot(gp_Vec(along)));
                }
                auto a = base.Translated(gp_Vec(along) * -50),
                     b = base.Translated(gp_Vec(along) * 50);
                auto pa = point(a, key + "/start"), pb = point(b, key + "/end");
                out.line(pa, pb, c.construction);
                out.entities.back().id = identity("curve/" + key);
                continue;
            }
            auto sources = references.curves(ref);
            // A face's boundary edges keep their geometric names; any other source has one
            // member set, named by its slot when the conversion asks for it.
            if (c.slotIdentity && ref.role != "Face") {
                domain::check(sources.size() == 1, "InvalidGeometry",
                              "A converted edge, curve or point source yields one member");
                sources[0].key = "slot/" + QString::number(slot);
            }
            for (auto &source : sources) {
                if (source.point) {
                    point(*source.point, "point/" + source.key);
                    continue;
                }
                GeomAdaptor_Curve adaptor(source.curve, std::min(source.first, source.last),
                                          std::max(source.first, source.last));
                if (c.analytic && adaptor.GetType() == GeomAbs_Circle &&
                    adaptor.Circle().Axis().Direction().IsParallel(normal, 1e-9)) {
                    circular(adaptor, source.key);
                    continue;
                }
                if (c.conics &&
                    (adaptor.GetType() == GeomAbs_Circle || adaptor.GetType() == GeomAbs_Ellipse) &&
                    elliptical(adaptor, source.key))
                    continue;
                if (adaptor.GetType() != GeomAbs_Line) {
                    Handle(Geom_TrimmedCurve) trimmed =
                        new Geom_TrimmedCurve(source.curve, std::min(source.first, source.last),
                                              std::max(source.first, source.last));
                    auto converted = GeomConvert::CurveToBSplineCurve(trimmed);
                    auto spline = Handle(Geom_BSplineCurve)::DownCast(converted->Copy());
                    if (spline->IsPeriodic())
                        spline->SetNotPeriodic();
                    spline->Segment(spline->FirstParameter(), spline->LastParameter());
                    if (source.last < source.first)
                        spline->Reverse();
                    domain::check(
                        spline->Degree() <= 5 && spline->NbPoles() <= 64 && spline->NbKnots() <= 64,
                        "ResourceLimit", "Projected exact curve exceeds existing spline admission");
                    std::vector<sketch::Vec2> projected;
                    for (int i = 1; i <= spline->NbPoles(); ++i)
                        projected.push_back(project(spline->Pole(i)));
                    bool area = false;
                    for (auto a : projected)
                        for (auto b : projected) {
                            double ax = a.x - projected[0].x, ay = a.y - projected[0].y,
                                   bx = b.x - projected[0].x, by = b.y - projected[0].y;
                            area = area || std::abs(ax * by - ay * bx) >
                                               1e-12 * std::hypot(ax, ay) * std::hypot(bx, by);
                        }
                    bool closed = source.curve->Value(source.first)
                                      .Distance(source.curve->Value(source.last)) <= 1e-6;
                    domain::check(!closed || area, "InvalidGeometry",
                                  "Closed curve projection collapses to a line or point");
                    sketch::Entity e;
                    e.id = identity("curve/" + source.key);
                    e.kind = "Spline";
                    e.construction = c.construction;
                    e.degree = spline->Degree();
                    e.start = spline->FirstParameter();
                    e.sweep = spline->LastParameter() - e.start;
                    for (int i = 1; i <= spline->NbPoles(); ++i) {
                        e.poles.append(
                            point(spline->Pole(i), source.key + "/pole/" + QString::number(i)));
                        e.weights.push_back(spline->Weight(i));
                    }
                    e.a = e.poles[0];
                    for (int i = 1; i <= spline->NbKnots(); ++i) {
                        e.knots.push_back(spline->Knot(i));
                        e.multiplicities.push_back(spline->Multiplicity(i));
                    }
                    out.entities.push_back(e);
                    continue;
                }
                auto a = source.curve->Value(source.first), b = source.curve->Value(source.last);
                domain::check(sketch::length(project(a), project(b)) > 1e-9, "InvalidGeometry",
                              "Projected edge collapses to a point");
                auto pa = point(a, source.key + "/start"), pb = point(b, source.key + "/end");
                out.line(pa, pb, c.construction);
                out.entities.back().id = identity("curve/" + source.key);
            }
        }
        out.validate();
        return out;
    } catch (const Standard_Failure &e) {
        throw domain::Error("InvalidGeometry",
                            QString("Exact conversion failed: ") + e.GetMessageString());
    }
}
} // namespace cad::geometry
