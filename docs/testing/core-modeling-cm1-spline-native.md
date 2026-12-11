# CM1 — Spline operands of projected edges, natively: verification

Date: 10 December 2026. Branch: `review/cm1-native-spline-operands-20261210`, from `main`
at `47aff81` (after pull requests #11 and #12 merged).
Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10, OCCT 7.9).
Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c and 7.4c
remain Blocked and were not run.

This branch adds a native test only. No production source changed. The behaviour it
exercises is described in the
[conic conversion decision](../decisions/core-modeling-cm1-conic-conversion.md); its store
cases are in the [conic conversion verification](core-modeling-cm1-conic-conversion.md),
which listed the spline cases as store-only. Artifacts are in
[artifacts/core-modeling/cm1-spline-native-20261210](artifacts/core-modeling/cm1-spline-native-20261210/).

## Status

| Kind | Outcome |
|---|---|
| Experiments | None; no Module 0 shortcut. |
| Production implementation | Unchanged; the cases below were already implemented. |
| Native verification | Pass on the available Mac at five Cocoa scales for the spline cases below, synthetic Qt input. |
| Full acceptance | Blocked: the [limits](#limits) below, and the platform, device and resource gates. Rows CM-017, 018 and 033 stay Blocked. |

## What was tested

**Native test, `cm1.spline_native`** (`tests/core_modeling/spline_native.cpp`). Through
the desktop with synthetic input. Nothing is seeded:

1. On the Front Plane, four Spline tool clicks near (60, 0), (70, 30), (90, 30) and
   (100, 0) mm and Complete spline draw a cubic spline. Two Line tool clicks on its ends
   snap to its end control points, so the line shares them. The sketch is extruded
   10 mm. The measured volume equals the enclosed area, the line integral of x dy along
   the drawn spline and line, times 10 mm (relative tolerance 1e-8).
2. In the Support editor, Convert Entities into a new sketch: two Edge sources, the one
   curved candidate at the top and the one straight candidate at the top; preview and
   apply. The stored conversion has slot identity and is version 4. The members are one
   Spline with four control points, whose two inner ones equal the drawn ones
   (1e-12 m), and one Line.
3. Edit Sketch on the converted sketch:
   - four Spline tool clicks under the projected straight edge and Complete spline draw
     a second spline. *Curve tangent* in the PropertyManager makes it tangent to the
     projected edge, with the contact parameters typed in;
   - two Line tool clicks beside the projected spline near (97, 8) mm draw a line.
     *Curve tangent* makes it tangent to the projected spline at its start;
   - two construction points are made Horizontal with the projected spline's control
     point near (70, 30) mm and Vertical with the one near (90, 30) mm.

   After Finish, each CurveTangent has the same point on both curves (1e-9 m) and
   parallel derivatives (sine below 1e-8). The drawn spline touches the edge inside it.
   The points are level with and under the control points (1e-9 m). The projected spline
   and edge have not moved.
4. Edit Sketch again. A press on the projected control point near (70, 30) mm selects
   it, and dragging it shows the read-only message for converted members. After release
   the sketch is unchanged. Cancel, then save, close and reopen; the volume and the
   sketches are unchanged.

**What the drag shows.** The read-only message appears while the pointer is held. On
release the context line returns to the sketch's state ("Supported sketch … · Editing"),
so the message is no longer visible. The test checks it during the drag. A double-click
on a generated dimension (`cm1.conic_native`) keeps the message after the gesture. This
branch does not change the behaviour.

## Results

| Check | Result |
|---|---|
| `cm1_spline_native`, Cocoa at 100, 125, 150, 175, 200 % | 1 of 1 at each scale; the test checks the expected device pixel ratio |
| `cm0.coverage` and the CM1 tests (`ctest.txt`) | 20 of 20 passed (53 s) |
| Clang static analysis of `spline_native.cpp` | No findings |
| Format, core-modeling, isolation, source and specification checks | Pass |
| Falsification (three deliberate source changes) | Three caught. See below. |

The full suite was not rerun: no production source changed, and the one new test runs
in the CM1 set above.

### Hosted CI

Pull request #13 ran the CI workflow on commit `865b9fc` (Actions run 48720360496), headless
and without the hardware-only benchmark. All three systems passed on the first attempt.
The headless runs include `cm1.spline_native` on the offscreen platform.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 144 of 144 | 1,194 s |
| macOS arm64 | 144 of 144 | 1,242 s |
| Windows x86_64 | 144 of 144 | 1,400 s |

After `main` (with pull request #10) was merged into the branch, the merge commit
`993925e` ran again (Actions run 48739603348, first attempt), headless as above. Pull
request #13 then merged into `main` as `5d55a23` on 11 December 2026.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 145 of 145 | 832 s |
| macOS arm64 | 145 of 145 | 1,604 s |
| Windows x86_64 | 145 of 145 | 1,437 s |

### Falsification

Run on 10 December 2026 with the offscreen platform, on the final test source. Each
break was rebuilt and the source restored afterwards; the restored build passed the
native runs above.

1. The solver given the pinned spline again (`ExactSpline` replaced by `GCS::BSpline` in
   `src/sketch/Solver.cpp`): the sketch solve failed with "Conflicting constraints".
2. The drag of a converted member not refused (`convertedMember` check removed from the
   drag handler in `apps/desktop/SketchPanel.cpp`): the read-only message was not shown.
3. The Curve tangent direction never reversed (`c.reversed = false` in
   `SketchPanel::addRelation`): the solve failed with "PlaneGCS failed to converge".

## Coverage register

Rows CM-017 and CM-018 (a point Horizontal or Vertical with a control point of a projected
spline) and CM-033 (Spline/ProjectedEdge) now cite this document and the native test in
place of "not exercised natively". All three stay Blocked.

## Limits

- Members are picked from the PropertyManager's entity list, not on the canvas or in the
  viewport. The drag in step 4 is a canvas gesture, but no relation is made by picking.
- Curve tangency needs contact parameters, typed into the PropertyManager. The test
  types values that start the contact points near each other.
- The repair after an upstream change is still exercised through the store only
  (`cm1.conic_conversion`), not natively.
- A drawn ellipse tangent to a projected straight edge (CM-034) is still store-only.
- This test makes no upstream change. Pull request #10, merged into this branch from
  `main` on 11 December 2026, lets references follow upstream edits; the native spline
  case does not exercise it.

## Not run

- Windows and Linux native sessions, macOS x86_64, the physical 8 GB baseline, input
  devices and assistive technology, and the deferred gates 6.1b, 6.4c and 7.4c. All
  remain Blocked.
- A person at the mouse. All input is synthetic Qt widget input.
