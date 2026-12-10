# CM1 — Converted ellipses, and spline and ellipse operands of projected edges

10 December 2026. Branch `review/cm1-conic-conversion-20261210`, from
`review/cm1-analytic-conversion-20261210` (pull request #11, not merged). It is the next
CM1 item on the open-work list: spline and ellipse operands of projected edges. Preserve
deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB baseline.

## Problems

1. **Ellipses converted to splines.** Version 3 conversions keep a circle parallel to the
   target circular. Every other circle, and every ellipse, still became an exact rational
   B-spline, with one Fixed point per control point and no centre.
2. **A spline could not become tangent to fixed geometry.** The pinned PlaneGCS
   `BSpline::Value` returns a point with no derivatives. The project evaluates the contact
   of a CurveTangent relation through it (`sketch/CurveConstraint.hpp`, `CurveCoordinate`),
   so the solver saw no way to move a spline's control points or its contact parameter. A
   spline became tangent only by moving the other curve. Against a converted edge, which
   is fixed, the solve failed: "Conflicting constraints", or "PlaneGCS failed to
   converge". This holds in any sketch, not only a converted one: a spline tangent to a
   line with Fixed end points failed the same way.

## Decision

**Ellipses.** A conversion with `curves: "Conic"` is version 4. On top of version 3:

- A circle whose axis is not parallel to the target normal, and an ellipse in any
  plane, convert to an **Ellipse** (a closed source) or an **EllipticalArc**. Orthographic
  projection maps an ellipse to an ellipse. The converter takes the source's two
  semi-axis vectors through the conversion's rotation, scale and translation. Its major
  axis is where the projected radius is largest.
- The centre and the focus on the major axis are generated points, held by Fixed
  relations. A generated **MinorRadius** dimension, and for an arc **StartAngle** and
  **Sweep**, fix the rest. The canvas shows them; they are read-only like the version 3
  dimensions. The 10 December decision that converted geometry shows its dimensions
  covers these.
- The sketch arc runs counter-clockwise about the target normal from its major axis. If
  the projection reverses the source's sense, the start is taken at the source's last
  end point.
- An edge-on projection (minor radius 1 nm or less), or one whose foci coincide (a
  circle), keeps the spline path. Edge-on, a closed curve is still refused with
  `InvalidGeometry`.

New conversions made in the Support editor are version 4. The project reader requirement
is rank 22, `;conversion-v4=1`; a version 4 conversion under an older manifest is refused
with `IncompatibleSchema`. Version 1, 2 and 3 conversions keep their members.

Version 4 rather than a changed version 3: pull request #11 is not merged, but a file
written by it would have tilted circles as splines. Changing version 3 would turn those
members into ellipses under the relations that use them.

**Spline tangency.** The solver now builds each spline as `ExactSpline`, a project-owned
subclass of the pinned `GCS::BSpline`, in `sketch/CurveConstraint.hpp`. Its `Value` adds
the derivatives with respect to the curve parameter and to each control-point
coordinate. The pinned PlaneGCS files are still copied unmodified. Weights and knots are
solver constants, so they need no derivative. Only CurveTangent evaluates a spline
through `Value`. Point-on-spline (`Coincident`) evaluates the basis itself in the pinned
constraint and is unchanged.

## Operands now covered

- A line Tangent to a converted ellipse (store and native).
- A drawn ellipse tangent to a projected straight edge (store).
- A drawn spline tangent to a projected straight edge (store), and in plain sketches a
  spline tangent to a fixed line, to a fixed circle, and a free line tangent to a held
  spline.
- A line tangent to a projected spline edge (store).
- Points Horizontal and Vertical to control points of a projected spline (store).

## Not done

- A projection that is itself a circle (for example, a tilted ellipse seen round) stays
  a spline.
- Curve tangency still needs contact parameters that put the two contact points close to
  each other. Started from inconsistent contacts, a spline tangent to a fixed line can
  still fail to converge. The desktop's tangency inference proposes consistent contacts.
- Members are picked from the PropertyManager's entity list in the native test, not on
  the canvas or in the viewport; the spline cases are not driven natively.
- Parabolas and other curves still convert to splines.
