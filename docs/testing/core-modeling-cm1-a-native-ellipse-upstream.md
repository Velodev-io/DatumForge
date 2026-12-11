# CM1 — A drawn ellipse tangent to a projected edge, and upstream edits through the desktop: verification

Date: 11 December 2026. Branch: `review/cm1-a-native-ellipse-upstream-20261211`, from
`main` at `bb7d6f3` (after pull requests #10, #13 and #14 merged).
Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10, OCCT 7.9).
Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c and 7.4c
remain Blocked and were not run.

This branch changes native tests only. No production source changed. The behaviour it
exercises is described in the
[conic conversion decision](../decisions/core-modeling-cm1-conic-conversion.md) and the
[upstream-follow decision](../decisions/core-modeling-cm5-upstream-follow.md). Artifacts
are in
[artifacts/core-modeling/cm1-a-native-ellipse-upstream-20261211](artifacts/core-modeling/cm1-a-native-ellipse-upstream-20261211/).

## Status

| Kind | Outcome |
|---|---|
| Experiments | None; no Module 0 shortcut. |
| Production implementation | Unchanged; the cases below were already implemented. |
| Native verification | Pass on the available Mac at five Cocoa scales for the cases below, synthetic Qt input. |
| Full acceptance | Blocked: the [limits](#limits) below, and the platform, device and resource gates. Rows CM-017, 018, 019, 022, 029, 033 and 034 stay open. |

## What was tested

**What an upstream edit does through the desktop.** Before writing the checks, the
edit was driven by hand in the test to see which path is real now that references follow
upstream edits (pull request #10). Edit Sketch on the source sketch, a double-click on a
dimension label, a new value in Modify (Preview, then Apply) and Finish Sketch rebuild
the body. The conversion follows the changed edge with no repair step, and the sketch
that holds the drawn relations is solved again against it. Without following (see
falsification 1), the same Finish is refused with "ReferenceMissing: Source topology is
missing; choose a replacement explicitly". The tests below drive the following path.

A shared helper, `changeDimension` in `tests/core_modeling/NativeCM5.hpp`, makes the
edit. It waits until two paints place the dimension label in the same spot before it
double-clicks.

**`cm1.model_edge_native`**, new step 5. The box's 30 mm depth becomes 35 mm. Then:
- the volume is 40 × 35 × 10 mm³;
- the projected vertex is at (0, 35) mm and the projected edge still runs from (0, 0)
  to (40, 0) mm;
- the point on the edge that is 50 mm from the vertex moves to
  x = √(50² − 35²) ≈ 35.707 mm, and the points aligned with it and with the vertex
  follow (1e-6 mm);
- the circle concentric with the vertex moves to it, the circle tangent to the edge
  keeps its 4 mm radius, and the sketch is fully defined;
- save and reopen keep the deeper box and the sketches.

**`cm1.analytic_native`**, new step 5. The hole's 5 mm radius becomes 6 mm. Then:
- the volume is (1200 − 36π) × 10 mm³;
- the converted circle has radius 6 mm and its read-only generated Diameter is 12 mm;
- its centre is the hole's, and the drawn 8 mm circle is still concentric with it
  (1e-9 m);
- the sketch is fully defined; save and reopen keep it.

**`cm1.spline_native`**, two additions.
- Step 1 now adds a Distance of 20 mm between the plate spline's two inner control
  points, so there is a dimension to edit upstream.
- Step 3 now also draws an ellipse with three Ellipse tool clicks under the projected
  straight edge and makes it Tangent to the edge through the PropertyManager (row
  CM-034, Ellipse/ProjectedEdge). After Finish, the edge in the ellipse's frame scaled to
  a unit circle is at distance one from the centre (1e-9).
- New step 5: the Distance becomes 24 mm. Then:
  - the inner control points of the source sketch are 24 mm apart, and the volume
    matches the new enclosed area (relative 1e-8);
  - the projected control points equal the source's (1e-12 m) and have moved;
  - the points Horizontal and Vertical with them follow (1e-9 m);
  - both Curve tangent relations touch again, and the ellipse is still tangent to the
    edge;
  - save and reopen keep the result.

`cm1.conic_native` is unchanged but includes the edited header, so it was rerun.

**A test defect found on Cocoa.** The first native run of `cm1.analytic_native` failed
at every scale: Modify never opened. Step 4 leaves a `test::whenModal` hook waiting for a
dialog that must not open (the read-only check). On Cocoa that hook took step 5's Modify
dialog and rejected it; offscreen, the timing let the new hook win. The test now releases
the step 4 hook after its check, and the helper's comment says so. No product behaviour
was involved.

## Results

| Check | Result |
|---|---|
| `cm1_spline_native`, `cm1_model_edge_native`, `cm1_analytic_native`, `cm1_conic_native`, Cocoa at 100, 125, 150, 175, 200 % | 1 of 1 at each scale for each (20 runs); the tests check the expected device pixel ratio |
| The CM1 and CM0 tests and `cm5.topology_follow` (`ctest.txt`) | 22 of 22 passed (49 s) |
| The other tests that include `NativeCM5.hpp` (`cm5.workflow_contracts`, `cm5.drawn_courses`, `cm5.course_rows`; `ctest-native-header.txt`) | 3 of 3 passed (118 s) |
| Clang static analysis of the three changed tests | No findings |
| Format, core-modeling, isolation, source and specification checks | Pass |
| Falsification (two deliberate source changes) | Both caught. See below. |

The full suite was not rerun: no production source changed.

### Hosted CI

Pull request #15 ran the CI workflow on commit `de0cf5f` (Actions run 48750882230),
headless and without the hardware-only benchmark. All three systems passed on the first
attempt. The headless runs include the four native tests above on the offscreen platform.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 145 of 145 | 1,070 s |
| macOS arm64 | 145 of 145 | 1,632 s |
| Windows x86_64 | 145 of 145 | 1,134 s |

### Falsification

Run on 11 December 2026 with the offscreen platform. Each break was rebuilt and the
source restored afterwards; the restored build passed the native runs above.

1. References do not follow upstream edits (`followTopology` in
   `src/geometry/occt/TopologyFollow.cpp` returns nothing): in all three tests the
   upstream Finish was refused with "ReferenceMissing: Source topology is missing; choose
   a replacement explicitly".
2. The solver drops line–ellipse tangency (`addConstraintTangent(lines[a], ellipses[b])`
   removed in `src/sketch/Solver.cpp`): `cm1.spline_native` failed at the sketch solve.
   This break stops the test before the tangency check itself runs.

## Coverage register

Rows CM-017, 018, 019, 022, 029, 033 and 034 cite this document. Their dependency
notes record that the upstream edit passes natively for the cases above. CM-034's
Ellipse/ProjectedEdge result now names the native drawn-ellipse case. CM-023 (Coradial)
is not cited: no upstream step here exercises it. All stay open.

## Limits

- An upstream edit that changes the source topology needs an explicit replacement in
  the Support editor. That repair is exercised through the store only
  (`cm1.conic_conversion`, `cm1.model_edge_operands`), not natively.
- Members are picked from the PropertyManager's entity list, not in the viewport.
- The upstream edits are dimension changes that keep the topology. Other upstream edits
  (a feature's depth, a suppressed or deleted source) are not driven natively here.
- The source plate's spline is under-defined apart from the one Distance; the test
  checks relations against wherever the solver puts it, not fixed positions.

## Not run

- Windows and Linux native sessions, macOS x86_64, the physical 8 GB baseline, input
  devices and assistive technology, and the deferred gates 6.1b, 6.4c and 7.4c. All
  remain Blocked.
- A person at the mouse. All input is synthetic Qt widget input.
