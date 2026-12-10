#pragma once
// Worker-only PlaneGCS adapter. Exact Value/derivative evaluation comes from
// the pinned curve classes; the project owns parameter/contact semantics.
#include <GCS.h>
#include <algorithm>
#include <memory>
namespace cad::sketch {
class CurveCoordinate final : public GCS::Constraint {
    std::unique_ptr<GCS::Curve> curve;
    double lower, upper;
    int coordinate;
    void reconstruct() {
        if (pvecChangedFlag) {
            int offset = 2;
            curve->ReconstructOnNewPvec(pvec, offset);
            pvecChangedFlag = false;
        }
    }

  public:
    CurveCoordinate(GCS::Curve &source, GCS::Point point, double *parameter, int axis, double first,
                    double last, int identity)
        : curve(source.Copy()), lower(first), upper(last), coordinate(axis) {
        pvec = {axis ? point.y : point.x, parameter};
        curve->PushOwnParams(pvec);
        origpvec = pvec;
        setTag(identity);
    }
    GCS::ConstraintType getTypeId() override {
        return GCS::None;
    }
    double error() override {
        reconstruct();
        auto p = curve->Value(*pvec[1], 0);
        return scale * (*pvec[0] - (coordinate ? p.y : p.x));
    }
    double grad(double *parameter) override {
        if (findParamInPvec(parameter) < 0)
            return 0;
        reconstruct();
        auto value = curve->Value(*pvec[1], parameter == pvec[1] ? 1 : 0, parameter);
        return scale * ((parameter == pvec[0] ? 1 : 0) - (coordinate ? value.dy : value.dx));
    }
    double maxStep(GCS::MAP_pD_D &direction, double limit = 1.) override {
        auto i = direction.find(pvec[1]);
        if (i == direction.end() || i->second == 0)
            return limit;
        double step = (i->second > 0 ? upper - *pvec[1] : lower - *pvec[1]) / i->second;
        return std::max(0., std::min(limit, step));
    }
};
// The pinned BSpline::Value returns no derivatives, so a constraint that evaluates a spline
// through it (CurveCoordinate, the contact of CurveTangent) could not move the spline's
// parameter or control points: a spline became tangent only by moving the other curve. This
// project-owned spline adds the derivative with respect to the curve parameter (scaled by
// `du`) and to each control-point coordinate. Weights and knots are solver constants here.
class ExactSpline final : public GCS::BSpline {
  public:
    ExactSpline() = default;
    explicit ExactSpline(const GCS::BSpline &source) : GCS::BSpline(source) {}
    GCS::DeriVector2 Value(double u, double du, const double *derivparam = nullptr) const override {
        double xw, yw, w, dxw, dyw, dw;
        valueHomogenous(u, &xw, &yw, &w, &dxw, &dyw, &dw);
        GCS::DeriVector2 out(xw / w, yw / w);
        out.dx = du * (dxw * w - xw * dw) / (w * w);
        out.dy = du * (dyw * w - yw * dw) / (w * w);
        if (!derivparam)
            return out;
        // Basis functions of the degree + 1 controls that act at u, as in valueHomogenous.
        size_t first = 0;
        for (size_t j = 1; j < mult.size() && *knots[j] <= u; ++j)
            first += mult[j];
        if (first >= poles.size())
            first = poles.size() - degree - 1;
        for (size_t i = 0; i <= size_t(degree); ++i) {
            auto &pole = poles[first + i];
            if (pole.x != derivparam && pole.y != derivparam)
                continue;
            GCS::VEC_D unit(degree + 1);
            unit[i] = 1;
            double share = *weights[first + i] *
                           BSpline::splineValue(u, first + degree, degree, unit, flattenedknots) /
                           w;
            (pole.x == derivparam ? out.dx : out.dy) += share;
        }
        return out;
    }
    ExactSpline *Copy() override {
        return new ExactSpline(*this);
    }
};
} // namespace cad::sketch
