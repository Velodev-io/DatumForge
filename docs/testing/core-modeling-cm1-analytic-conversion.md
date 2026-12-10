# CM1 — Converted circles and arcs stay circular: verification

Date: 10 December 2026. Branch: `review/cm1-analytic-conversion-20261210`, from `main` at
`73487c2`. Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10,
OCCT 7.9). Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c
and 7.4c remain Blocked and were not run.

The behaviour and storage are described in the
[decision](../decisions/core-modeling-cm1-analytic-conversion.md). Artifacts are in
[artifacts/core-modeling/cm1-analytic-conversion-20261210](artifacts/core-modeling/cm1-analytic-conversion-20261210/).

## Status

| Kind | Outcome |
|---|---|
| Experiments | None; no Module 0 shortcut. |
| Production implementation | Done for the slice below: version 3 conversions, Circle and Arc members with read-only generated dimensions, reader rank 21. |
| Native verification | Pass on the available Mac at five Cocoa scales, synthetic Qt input. |
| Full acceptance | Blocked: the [limits](#limits) below, and the platform, device and resource gates. Rows CM-022 and CM-023 stay Blocked. |

## What was tested

**Store and converter test, `cm1.analytic_conversion`**
(`tests/core_modeling/analytic_conversion.cpp`).

- *Storage.* A version 3 map has `curves: "Analytic"` and round-trips, with and without
  slot identity. A version 3 map without `curves`, with `curves: "Spline"`, or relabelled
  version 2 is refused.
- *Parallel circle.* A 10 mm circle 40 mm above the target, converted with a quarter
  turn, scale 0.5 and a translation, becomes a Circle of radius 5 mm with its centre at
  the closed-form position (9, 25) mm. It has a Fixed centre and a 10 mm Diameter. Each
  generated id is the expected UUIDv5. Converting twice gives the same sketch. The same
  circle without the version 3 flag is still a spline. In a plane tilted 60° it is a
  spline with no Diameter.
- *Parallel arcs.* An arc (start 0.3 rad, sweep 1.2 rad) in a plane facing the target
  and in one facing away. Both become Arcs with the source's centre and end points and
  a 1.2 rad sweep. The start angle is 0.3 rad facing and −1.5 rad facing away. Radius,
  StartAngle and Sweep equal the arc's.
- *Model edges through the project store.* A D-shaped plate: a 40 mm straight edge
  closed by a 20 mm radius half circle, with a 4 mm radius hole at (20, 8) mm, 10 mm
  high. Convert Entities, with slot identity and analytic curves, projects the hole's
  top edge and the half circle's top edge into a sketch 10 mm above. The hole becomes
  a Circle with an 8 mm Diameter. The half circle becomes an Arc of radius 20 mm, start
  0 and sweep π. Drawn into that sketch:
  - a circle Concentric with the hole, radius 6 mm;
  - an arc Concentric with the hole, radius 9 mm;
  - a circle Coradial with the hole;
  - an arc Coradial with the half circle.

  Each centre and radius is checked after solving. Then:
  - changing or removing each generated Diameter, Radius, StartAngle and Sweep, making
    the Diameter driven, and changing the circle's radius are each refused with
    `UnsupportedOperation`;
  - `model::generatedConstraint` finds exactly the six generated constraints and none
    of the drawn relations;
  - the hole moves to (20, 10) mm; its source is replaced explicitly, and every drawn
    centre follows it while the member identities stay;
  - save and reopen; the manifest ends with `;conversion-v2=1;conversion-v3=1`; the
    same file with the older manifest is refused with `IncompatibleSchema`.

**Native test, `cm1.analytic_native`** (`tests/core_modeling/analytic_native.cpp`).
Through the desktop with synthetic input:

1. Draw a 40 × 30 rectangle and a 5 mm radius hole on the canvas, relate and dimension
   them, and extrude 10 mm; the volume (40 × 30 − 25π) × 10 mm³ is measured.
2. In the Support editor, Convert Entities into a new sketch: add an Edge source,
   choose the hole's top edge from the exact candidates, preview and apply. The stored
   conversion has slot identity and analytic curves. The member is a Circle of radius
   5 mm at the hole's centre, with a Diameter.
3. Open the converted sketch, draw a circle with pointer clicks, and make it Concentric
   with the converted circle and of radius 8 mm through the entity list. After Finish
   its centre is the hole's centre and the sketch is fully defined.
4. Open it again. The generated Diameter's label is drawn on the canvas. A double-click
   on the label shows the read-only message and opens no Modify dialog; the sketch is
   unchanged. Cancel, then save, close and reopen; the volume and the sketches are
   unchanged.

**Existing native test, `cm1.model_edge_native`.** Its conversion is now version 3.
The box has no circular edges, so its members are unchanged. It was rerun natively.

## Results

| Check | Result |
|---|---|
| Full suite, `ctest --preset macos-debug -j2` | 141 of 142 enabled passed (752 s). The failure is explained below. |
| `cm1.analytic_conversion` after the two extra relation cases | Pass |
| CM1, CM4 support and CM0 tests on the final source, after falsification and with this document (`ctest-rerun.txt`) | 26 of 26 passed, including `cm0.coverage` |
| `cm1_analytic_native` and `cm1_model_edge_native`, Cocoa at 100, 125, 150, 175, 200 % | 3 of 3 at each scale for each; the test checks the expected device pixel ratio |
| Clang static analysis of the 8 changed or new sources | No findings |
| Format, architecture, core-modeling, isolation, source and specification checks | Pass |
| Falsification (six deliberate source changes) | Five caught; one is covered by a second check. See below. |

The failure in the full run was `cm0.coverage`. The register already cited this
document, which had not been written. It passes now. After the full run, the store test
gained the arc Concentric with the hole and the circle Coradial with it. That test, the
CM1 and CM4 support tests and the CM0 checks were rerun (`ctest-rerun.txt`); the full
suite was not rerun.

### Hosted CI

Pull request #11, Actions run 48487873550 on commit `d570521`, headless and without the
hardware-only benchmark. All three systems passed on the first attempt.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 141 of 141 | 1,177 s |
| macOS arm64 | 141 of 141 | 1,337 s |
| Windows x86_64 | 141 of 141 | 968 s |

### Falsification

Run on 10 December 2026, each followed by restoring the source. The restored build
passed the CM1 and CM4 support tests.

1. `Convert.cpp`: the analytic branch disabled. The store test failed: the circle came
   back as a spline with its pole points.
2. `SupportEditing.cpp`: only `Fixed` counted as generated. The store test failed:
   `Expected UnsupportedOperation, got :`.
3. `ProjectStore.cpp`: the version 3 reader check removed. The store test **passed**. A
   second check refuses the file: any stored collection whose own requirement is above
   the manifest's is refused, and a version 3 conversion's requirement is 21.
4. `ProjectStore.cpp`: that requirement lowered to 20. The store test failed at the
   version 3 reader check.
5. Both 3 and 4 together. The store test failed: the saved manifest no longer ends with
   `;conversion-v3=1`.
6. `DimensionUI.cpp`: the read-only check disabled. The native test failed: the
   read-only message was not shown.

## Coverage register

Row CM-022 records Circle/CircularEdge (store and native) and Arc/CircularEdge
(store) as passing. Row CM-023 records external projected circular geometry as passing
for a parallel circular edge. Both cite the decision and this document. Both stay
Blocked.

## Limits

- Only a circle whose axis is parallel to the target normal stays circular. A tilted
  circle, an ellipse and a spline still convert to splines, so spline and ellipse
  operands of a projected edge (CM-033, CM-034) still have no case.
- Existing version 1 and 2 conversions keep their spline members.
- Members are picked from the PropertyManager's entity list, not on the canvas or in the
  viewport. The repair after the hole moves is exercised through the store, not
  natively.
- The read-only message is replaced by the sketch status when the worker next reports;
  the native test checks it straight after the double-click.
- A conversion still needs an explicit source repair after an upstream change on this
  branch. Pull request #10, not merged here, lets references follow upstream edits;
  the store test accepts either inspection state.

## Not run

- Windows and Linux native sessions, macOS x86_64, the physical 8 GB baseline, input
  devices and assistive technology, and the deferred gates 6.1b, 6.4c and 7.4c. All
  remain Blocked.
- A person at the mouse. All input is synthetic Qt widget input.

Superseded in part later on 10 December 2026: a version 4 conversion also keeps a circle
in any other plane, and an ellipse, elliptical. See
[core-modeling-cm1-conic-conversion.md](core-modeling-cm1-conic-conversion.md).
