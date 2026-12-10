# CM1 — Converted ellipses, and spline and ellipse operands of projected edges: verification

Date: 10 December 2026. Branch: `review/cm1-conic-conversion-20261210`, from
`review/cm1-analytic-conversion-20261210` at `d570521` (pull request #11, not merged).
Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10, OCCT 7.9).
Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c and 7.4c
remain Blocked and were not run.

The behaviour and storage are described in the
[decision](../decisions/core-modeling-cm1-conic-conversion.md). Artifacts are in
[artifacts/core-modeling/cm1-conic-conversion-20261210](artifacts/core-modeling/cm1-conic-conversion-20261210/).

## Status

| Kind | Outcome |
|---|---|
| Experiments | None; no Module 0 shortcut. |
| Production implementation | Done for the slice below: version 4 conversions with Ellipse and EllipticalArc members and read-only generated dimensions, reader rank 22; the solver's spline with derivatives. |
| Native verification | Pass on the available Mac at five Cocoa scales for the converted ellipse, synthetic Qt input. The spline cases are store-only. |
| Full acceptance | Blocked: the [limits](#limits) below, and the platform, device and resource gates. Rows CM-017, 018, 033 and 034 stay Blocked. |

## What was tested

**Converter, solver and store test, `cm1.conic_conversion`**
(`tests/core_modeling/conic_conversion.cpp`).

- *Storage.* A version 4 map has `curves: "Conic"` and round-trips. `curves: "Analytic"`
  under version 4, a version 4 map relabelled version 3, and a conic conversion without
  analytic curves are refused with `InvalidInput`.
- *Tilted circle.* A 10 mm circle in a plane tilted 60° becomes an Ellipse: centre
  (5, 3) mm, focus on the X axis at √(10² − 5²) mm, minor radius 5 mm. The centre and
  focus have Fixed relations and the minor radius a MinorRadius dimension, each with
  the expected UUIDv5 id. 24 points of the source circle lie on the converted ellipse to
  10⁻¹². Version 3 keeps it a spline. Edge-on it is still refused with
  `InvalidGeometry`.
- *Parallel ellipse.* A 20 × 8 mm ellipse turned 30° in its plane, converted with a
  quarter turn and scale 1.5, gives semi-axes 30 and 12 mm. 24 transformed source points
  lie on it, and its centre is the transformed centre.
- *Elliptical arcs.* An ellipse arc in a plane facing the target, the same facing away,
  and an arc of a circle in a tilted plane. Each becomes an EllipticalArc with the
  source's two end points, its middle point and its sweep. It has MinorRadius,
  StartAngle and Sweep dimensions.
- *Spline tangency in plain sketches.* A drawn spline tangent to a line with Fixed end
  points, in both operand orders; a drawn ellipse tangent to the same line; a free line
  tangent to a spline whose control points are Fixed; a spline tangent to a circle with
  a Fixed centre and a Radius. Each solves to the same contact point on both curves and
  parallel derivatives.
- *Model edges through the project store.* An elliptical boss, centre (30, 20) mm and
  semi-axes 20 × 10 mm. A plate bounded by a cubic spline over a 40 mm straight edge.
  Both are 10 mm high. A version 4 conversion projects the boss's top ellipse, the
  plate's top spline and its top straight edge into a sketch 10 mm above. The ellipse
  becomes an Ellipse; the spline keeps its four control points. Drawn into that sketch:
  - a line Tangent to the projected ellipse and Horizontal, which lands on its top;
  - a drawn ellipse with a 5 mm MinorRadius, tangent to the projected straight edge;
  - a drawn spline tangent to the projected straight edge;
  - a line tangent to the projected spline edge;
  - a point Horizontal with one control point of the projected spline and a point
    Vertical with another.

  Each tangency is checked after solving as above; the line on the ellipse is checked in
  the ellipse's frame. Then:
  - changing or removing the generated MinorRadius, moving the ellipse's focus and
    moving a projected control point are each refused with `UnsupportedOperation`;
  - `model::generatedConstraint` marks the projected ellipse's MinorRadius as generated
    and the drawn ellipse's as not;
  - the boss's minor semi-axis becomes 12 mm; its source is replaced explicitly, and the
    tangent line moves to the new top while every other relation holds;
  - save and reopen; the manifest ends with `;conversion-v3=1;conversion-v4=1`; the
    same file with the older manifest is refused with `IncompatibleSchema`.

**Native test, `cm1.conic_native`** (`tests/core_modeling/conic_native.cpp`). Through
the desktop with synthetic input:

1. Draw a 40 × 30 rectangle, relate and dimension it. Draw an elliptical hole with three
   Ellipse tool clicks. Extrude 10 mm; the volume, (1200 mm² − π·a·b) × 10 mm, is
   measured from the drawn semi-axes.
2. In the Support editor, Convert Entities into a new sketch: add an Edge source,
   choose the curved candidate at the top, preview and apply. The stored conversion has
   slot identity and conic curves. The member is an Ellipse with the hole's centre,
   major and minor semi-axes, and a MinorRadius.
3. Open the converted sketch, draw a line with pointer clicks, and make it Tangent to the
   converted ellipse and Horizontal through the entity list. After Finish the line
   touches the ellipse.
4. Open it again. The generated MinorRadius label is drawn on the canvas. A
   double-click on it shows the read-only message and opens no Modify dialog; the sketch
   is unchanged. Cancel, then save, close and reopen; the volume and the sketches are
   unchanged.

The hole's top edge is chosen as the one curved candidate at the top. An ellipse's
centre of mass in the candidate list is integrated roughly (15 µm off here), so it is
not matched against the centre.

**Existing tests.** `cm1.analytic_native` and `cm1.model_edge_native` now create
version 4 conversions. Their sources are a hole's circle parallel to the target and
straight edges, so their members are unchanged. Both were rerun natively.

## Results

| Check | Result |
|---|---|
| Full suite, `ctest --preset macos-debug -j2` | 144 of 144 enabled passed (927 s), including every spline and curve test with the new solver spline. |
| `cm0.coverage` and the CM1 tests with this document (`ctest-rerun.txt`) | 19 of 19 passed (89 s) |
| `cm1_conic_native`, `cm1_analytic_native`, `cm1_model_edge_native`, Cocoa at 100, 125, 150, 175, 200 % | 3 of 3 at each scale for each; the test checks the expected device pixel ratio |
| Clang static analysis of the 9 changed or new sources (`CurveConstraint.hpp` through `Solver.cpp`) | No findings |
| Format, architecture, core-modeling, isolation, source and specification checks | Pass |
| Falsification (eight deliberate source changes) | Seven caught; one is covered by a second check. See below. |

### Hosted CI

The CI workflow runs on pull requests to `main`, and pull request #12 was first based on
#11's branch, so the workflow was dispatched by hand on this branch: Actions run
48493729124 on commit `9ed281c`, headless and without the hardware-only benchmark. All
three systems passed on the first attempt.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 143 of 143 | 790 s |
| macOS arm64 | 143 of 143 | 1,299 s |
| Windows x86_64 | 143 of 143 | 1,554 s |

### Falsification

Run on 10 December 2026, each followed by restoring the source and rebuilding. The
restored build passed the native runs above.

1. The conic branch disabled: the tilted circle came back as a spline.
2. The solver given the pinned spline again: the store test failed with "Conflicting
   constraints", the original failure.
3. The arc start taken as if the projection never reversed: the facing-away arc's end
   point was wrong.
4. MinorRadius not counted as generated: the store test failed, `Expected
   UnsupportedOperation, got :`.
5. The same, natively: the read-only message was not shown.
6. The version 4 reader check removed: the store test **passed**. The general check
   still refuses the file: a stored collection whose requirement is above the
   manifest's.
7. That requirement lowered to 21: the store test failed at the version 4 reader check.
8. Both 6 and 7: the store test failed; the saved manifest no longer ends with
   `;conversion-v4=1`.

## Coverage register

Rows CM-017 and CM-018 record a point Horizontal or Vertical with a control point of a
projected spline as passing. CM-033 records Spline/ProjectedEdge, and CM-034
Ellipse/ProjectedEdge (also natively), as passing. All four cite the decision and this
document and stay Blocked.

## Limits

- A projection that is itself a circle stays a spline; parabolas and other curves still
  convert to splines.
- Curve tangency needs contact parameters that start the two contact points near each
  other. From inconsistent contacts a spline tangent to a fixed line can still fail to
  converge.
- The spline cases and the control-point relations are store-only. Members are picked
  from the PropertyManager's entity list, not on the canvas or in the viewport. The
  repair after the boss changes is exercised through the store, not natively.
- A conversion still needs an explicit source repair after an upstream change on this
  branch; pull request #10, not merged here, lets references follow. The store test
  accepts either inspection state.

## Not run

- Windows and Linux native sessions, macOS x86_64, the physical 8 GB baseline, input
  devices and assistive technology, and the deferred gates 6.1b, 6.4c and 7.4c. All
  remain Blocked.
- A person at the mouse. All input is synthetic Qt widget input.
