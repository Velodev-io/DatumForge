# CM5.e — Course sketches drawn natively

Date: 9 December 2026. Branch: `review/cm5-e-native-course-sketches-20261209`, from
`main` at `1fa7c41`. Platform: the available Mac only (Apple Silicon, macOS 27.2.1,
Qt 6.10, OCCT 7.9). Windows, Linux, the physical 8 GB baseline and the deferred gates
6.1b, 6.4c and 7.4c remain Blocked and were not run.

## What this closes

CM5.e.2 replayed the five course models natively, but on course sketches that were
installed through `SetSketches`. It recorded drawing those sketches with the native
sketch tools as a separate dependency and left the end-to-end course claim open.

This record closes that dependency on the available Mac. Each of the five course models
is now built with nothing seeded: the sketches are drawn on the sketch canvas, related
and dimensioned in the PropertyManager, solved by the worker and accepted, and the
features are built from them.

It does not close CM5.e. Fourteen of the 29 coverage rows still have no accepted native
build on a course model, and step e.5 is open.

## Status

| Layer | Status |
| --- | --- |
| Experiment | None. |
| Production implementation | Two changes, both in the desktop: the support editor offers the faces, edges and vertices of a modeling intent, and the arc tools join an arc end to an existing point it is placed on ([below](#production-changes)). |
| Engine and store verification | Unchanged. The engine and store tests of CM5.e.1 and e.3 still pass in the full suite. |
| Native verification | Pass on the available Mac: `cm5.drawn_courses`, five slots, in the full suite on the offscreen platform and at five effective Cocoa scales. Input is synthetic Qt pointer and widget input, not a person at the mouse. |
| Full acceptance | Blocked: the [deviations](#deviations-from-the-course) below, the 14 coverage rows without an accepted native build on a course model, CM5.e.5, and the platform, device and resource gates. |

## How a sketch is drawn in these tests

`tests/core_modeling/drawn_courses_cm5.cpp` (class `DrawnCoursesCM5`, CTest
`cm5.drawn_courses`) starts a disposable worker session with a new, empty Part. Nothing
is sent through `SetSketches` or `SetModelSupports`.

1. **Sketch.** Insert Sketch on a principal plane (`sketch` command), or Reference
   Geometry > Edit supports for the one sketch that lies on a face.
2. **Origin.** A construction point typed at 0, 0 and Fixed. The sketch has no origin
   entity of its own.
3. **Geometry.** Left clicks on the sketch canvas with the Line, Circle, 3 Point Arc,
   Tangent Arc and Point tools. Line ends, circle rims and hole centres are clicked
   1 to 3 mm off their places. The one exception is the slot of T5 Tutorial 1, noted in
   the deviations.
4. **Relations and dimensions.** Entities are selected in the entity list. A relation
   comes from the relation list and Add. A dimension is either a relation with a value
   (Length, Distance, Radius, Angle) or a Smart Dimension: a click to place it, the kind
   and value in its dialog, a worker preview, Apply.
5. **Solve.** Preview solves the draft in the worker. The status must be
   `FullyDefined · DOF 0`.
6. **Finish Sketch.** The revision must rise by exactly one. The accepted sketch is
   compared with the course coordinates and its constraint count is asserted.
7. **Features.** Built through the FeaturePanel, the contour dialog, Preview and Accept,
   as in CM5.e.2. A fresh exact `MeasurePart` is compared with the closed forms and the
   kernel-free oracle of `CourseT5.hpp` and `CourseT6.hpp` to 1e-9 relative. Then undo,
   redo, save, close and reopen.

## What is drawn

Counts are of the accepted sketch. "Tool joins" are constraints the arc tools record
themselves: tangency where a Tangent Arc leaves a curve, and an arc end kept on the
point it was clicked on.

| Course model | Sketch | Drawn | Tool joins | Relations and dimensions | Geometry check |
| --- | --- | --- | --- | --- | --- |
| T5 Tutorial 1 | Front Plane profile and holes | 13 lines, 11 arcs, 3 circles; 3 construction lines and 2 construction points | 8 tangent, 8 end | 54 | 29 points within 1e-9 mm |
| T5 Tutorial 2 | Front Plane section and centreline | 18 lines; 1 construction centreline | None | 33 | 18 corners within 1e-9 mm |
| T5 Tutorial 3 | Front Plane hooks | 6 lines, 8 arcs | 6 tangent, 8 end | 24 | 20 points within 1e-9 mm |
| T6 Tutorial 1 | Right Plane, sketch 1 | 2 circles on the origin | None | 2 | Both centred on the origin |
| | Right Plane, sketch 2 | 3 lines, 1 arc | 2 end | 8 | 5 points within 1e-9 mm |
| | Right Plane, sketch 3 | 2 circles, 3 lines | None | 12 | 5 points within 1e-9 mm; radii within 1e-12 m |
| T6 Tutorial 2 | Front Plane base | 6 lines | None | 11 | 6 corners within 1e-12 m |
| | Sketch on the base's right face | 1 line; 3 construction lines | None | 8 | Line ends in the world within 1e-12 m |

Features built from the drawn sketches, each measured against its closed form:

| Course model | Features | Result |
| --- | --- | --- |
| T5 Tutorial 1 | Extrude Blind 10 with 35° inward draft, Direction 2 Blind 15 | Volume equals the kernel-free swept-volume oracle. |
| T5 Tutorial 2 | Revolve 270° about the drawn centreline | Volume equals 1.5π times the section's first moment (Pappus). |
| T5 Tutorial 3 | Thin extrude, Mid Plane 20, 3 mm inward | Volume equals the loop minus its 3 mm inward offset, times 20. |
| T6 Tutorial 1 | Mid Plane 70; Mid Plane 62; the bottom contour of sketch 3 Mid Plane 18; the ring of sketch 3 Blind 12 and 34 | The closed-form volume after each feature; sketch 3 is read by two features and not consumed; bounds 70 × 56 × 163 mm. |
| T6 Tutorial 2 | Mid Plane 100; Extruded Cut Through All from the line on the face | 250000 mm³, then 232000 mm³; the attachment and both sketches come back on reopen. |

## Production changes

### The support editor offers a modeling intent's faces

`SupportEditor::referenceChoices` listed the faces, edges and vertices of legacy history
features only. A sketch could not be put on a face of an Extrude or Revolve intent
through the UI, although the model has accepted that reference since CM5.e.3. The
editor now lists each modeling intent the same way: a Face, Edge or Vertex entry that
is inspected and then chosen exactly. T6 Tutorial 2 puts its cut sketch on the base's
right face this way.

### The arc tools join an arc end to a point it is placed on

An arc has no end point entities: its ends follow from its centre, radius and two
angles. Before this change only one path recorded that an arc end belongs to a point,
a line chained from a Tangent Arc. An arc drawn between two existing line ends kept
free end angles. It could not be fully defined, and in a solve the lines moved away
from it.

The Centerpoint Arc, 3 Point Arc and Tangent Arc tools now record an `ArcCoincident`
join whenever an end of the new arc lies on an existing point (within 1e-10 m, which
means the click snapped to it). The engine and solver already had this constraint. A
line chained from such an end no longer records the join twice.

Regression: the full suite below ran on the final source.

## Deviations from the course

Each is something the course does that the desktop does not, or does differently. The
tests record it and work around it with native tools only.

1. **Selection is through the entity list.** Relations and dimensions select rows of
   the PropertyManager's entity list. Picking entities on the canvas is not exercised
   here.
2. **No sketch origin entity.** The origin is a typed, Fixed construction point.
3. **Face edges cannot be referenced from a sketch** (T6 Tutorial 2). The course
   dimensions the cut line from the face's edges. Projected-edge operands are an open
   CM1 item, so three construction lines from the face's corner stand for the edges.
4. **Convert Entities makes a read-only sketch of its own** (T6 Tutorial 1). The course
   converts the first feature's R28 edge into sketch 2 and draws three lines in the same
   sketch. A converted sketch cannot hold drawn geometry here, so the edge is drawn: a
   3 Point Arc between the line ends, concentric with the origin, radius 28. It is not
   associated with the feature's edge.

   Note added later on 9 December 2026: the CM1 model-edge operand work
   ([decision](../decisions/core-modeling-cm1-model-edge-operands.md)) makes a converted
   sketch editable and lets relations use projected edges and vertices, which covers
   deviations 3 and 4 in the product. That work is on its own review branch. This test
   was not changed and still uses the workarounds above. A circular edge such as the R28
   edge still converts to a B-spline, so Concentric to it has no case yet.
5. **The Right Plane sketch frame differs** (T6 Tutorial 1). The desktop's is +Y across
   and +Z up; the course's is −Z across and +Y up. The sketches are drawn as the course
   shows them on screen, so the part is the course part turned a quarter turn about X.
   The bounds are asserted in that orientation.
6. **Sketch Fillet is not offered by the desktop** (T5 Tutorials 1 and 3). The engine
   has sketch fillet, corner, power trim, offset, mirror and pattern edits, but the
   Trim / extend panel offers only its five line modes. Each fillet is drawn as a
   Tangent Arc.
7. **Endpoint tangency is recorded only by the Tangent Arc tool.** A fillet is tangent
   at both ends, and the tool records one. The other end is ended on the line's end
   point and the arc's centre is held square to that line with a Vertical or Horizontal
   relation between two points. Not tried: the Tangent relation between a line and an
   arc that share an end point.
8. **Ordinate dimensions are replaced by lengths** (T5 Tutorial 2: 35, 40, 45, 165).
   The centreline diameters are entered as the course has them.
9. **An Angle dimension is between line directions as drawn.** T6 Tutorial 2's 45° is
   entered as 135°. In T5 Tutorial 1 the lower half of the left block is drawn towards
   the notch so that 28° and 75° can be entered as the course has them.
10. **A sketch in a model that already has a feature gets no definition status.** Its
    preview goes through the model rebuild and returns no status text. For those
    sketches (T6 Tutorial 1 sketches 2 and 3, T6 Tutorial 2's cut sketch) the test asks
    the worker to solve the accepted sketch alone and requires `FullyDefined · DOF 0`.
11. **The slot of T5 Tutorial 1 is clicked at its nominal places.** Its seven arcs are
    chained Tangent Arcs, and each one's shape follows from the one before it. They are
    clicked at the course coordinates, which the canvas rounds to a pixel (about
    0.2 mm). The lines, holes and construction geometry of that sketch are drawn off
    their places like the rest.
12. **Viewport handles and the flipped cut side are not repeated here.** The seeded
    slots of CM5.e.2 exercise them. T5 Tutorial 3's thickness is typed as 3 mm.

## Native run that failed first

The first native Cocoa run failed two of the five drawn slots at all five scales, while
the same slots passed on the offscreen platform. Three of the six Tangent Arcs of T5
Tutorial 3 and six of the eight of T5 Tutorial 1 were joined normal to their source
curve, not tangent.

- **Cause:** the test moved the pointer with `QTest::mouseMove`. On Cocoa that move did
  not reach the canvas before the next click, so the Tangent Arc tool took its tangent
  or normal choice from the click itself.
- **Fix, in the test only:** the move is sent to the canvas with
  `QApplication::sendEvent`, as the wheel zoom is. The pointer is first returned to the
  curve end, which clears any earlier choice. Both slots now assert that no arc is
  joined normal.
- **What it shows about the product:** the tool decides tangent or normal from the
  first pointer move away from the end. A click with no move before it decides from the
  click position. That is how the tool is designed (its prompt says to return to the
  start to change the choice), not a defect.
- The failed logs are kept in the artifact folder under `first-native-run-failed/`.

## Coverage effect

Thirteen coverage rows that already had an accepted native build on a seeded course
sketch now also have one on a natively drawn course sketch: CM-120, 124, 125, 131, 132,
133, 134, 136, 138, 141, 144, 145 and 146.

The count of rows with an accepted native build on a course model stays at 15 of 29.
The fourteen others are unchanged by this work.

## What stays seeded

- The five `course…` slots of `WorkflowContractsCM5` (CM5.e.2) and its upstream-edit
  slot (CM5.e.3). They are kept as they were.
- Every scenario of `cm5.course_mutations` (CM5.e.3). Upstream and failure mutations
  are not replayed on drawn sketches.

## Test layout

The five drawn slots take about 90 s here. `cm5.workflow_contracts` alone took 75 s on
the hosted macOS runner and 91 to 94 s on the hosted Windows and Linux runners, against
a 300 s limit. The drawn slots are therefore a separate executable,
`cm5_drawn_courses`, with the same offscreen environment and 300 s limit. The helpers
both use are in `tests/core_modeling/NativeCM5.hpp`. No slot body of
`WorkflowContractsCM5` changed in the move.

## Verification

All on the available Mac, on the final source of the branch. Artifacts:
`docs/testing/artifacts/core-modeling/cm5-e-native-course-sketches-20261209/`.

| Check | Result |
| --- | --- |
| Full suite, `ctest --preset macos-debug -j2` | 137 of 137 enabled tests passed in 653 s (138 registered; `harness.deliberate_failure` is disabled by design). `cm5.drawn_courses` 89 s, `cm5.workflow_contracts` 60 s, `cm5.course_mutations` 109 s. |
| Native, `cm5_drawn_courses` on Cocoa | Passed at 100, 125, 150, 175 and 200 % effective scale: 5 slots each (QtTest totals 7 of 7), about 127 s per scale. |
| Native, `cm5_workflow_contracts` on Cocoa | Passed at the same five scales: 18 slots each (QtTest totals 20 of 20). Re-run because the helpers moved to a shared header. |
| Clang static analysis | Clean on the four changed sources: `apps/desktop/SketchPanel.cpp`, `apps/desktop/SupportEditor.cpp`, `tests/core_modeling/drawn_courses_cm5.cpp`, `tests/core_modeling/workflow_contracts_cm5.cpp`. |
| Format and structure | Pinned clang-format, architecture, core-modeling, isolation, source and specification checks pass; `git diff --check` is clean. |

The native runs use `CAD_NATIVE_TEST=1` with the expected device pixel ratio asserted
by the session, as in CM5.e.2 and e.3. The runner is `native-run.sh.txt`.

### Hosted CI, pull request #8

This branch went to hosted CI as part of pull request #8, together with the coverage-row
branch stacked on it. In the first run, Linux x86_64 passed. On the other two platforms,
`drawnCourseT5Tutorial1` failed in its save-and-reopen step:

- macOS arm64: the wait for the saved project to reopen returned false.
- Windows x86_64: one step earlier, the wait for the save to finish returned false.

On both platforms the earlier steps of that slot passed, including the build, the
closed-form volumes, undo and redo. The other four slots passed.

Both waits gave up after 15 s. A temporary probe timed each step on the available Mac in
the debug build; the probe is not in the source.

| Course | Save | Close | Reopen |
| --- | --- | --- | --- |
| T6 Tutorial 2 | 0.8 s | < 0.1 s | 0.9 s |
| T5 Tutorial 1 | 11.2 s | 0.1 s | 13.3 s |
| T5 Tutorial 3 | 2.1 s | < 0.1 s | 2.5 s |
| T6 Tutorial 1 | 1.3 s | < 0.1 s | 1.4 s |
| T5 Tutorial 2 | 1.9 s | < 0.1 s | 1.6 s |

The hosted macOS and Windows runners took about 1.5 times as long as Linux over the same
CM5 tests. The save and the reopen of the drawn T5 Tutorial 1 therefore ran past the
limit there. No assertion on a result failed.

The change is in `saveReopen` (`NativeCM5.hpp`): the save and reopen waits now allow
60 s, and every other wait keeps 15 s. The fix went in two commits: the first, after the
macOS failure, raised only the reopen wait; the second, after the Windows log, raised the
save wait as well. The hosted run of the first commit also failed on Linux x86_64 at the
save wait, where `cm5.drawn_courses` took 111 s against 86 s in the first run. After each, `cm5.drawn_courses`, `cm5.course_rows` and
`cm5.workflow_contracts` passed again on the available Mac.

An 11 s save and a 13 s reopen of a five-feature course part in the debug build are
slow. They are recorded here as a performance observation and were not investigated in
this step.

## Not run

- The final hosted CI result is recorded in the coverage-row evidence
  (`core-modeling-cm5-e-coverage-rows.md`).
- Windows and Linux native sessions, macOS x86_64, the physical 8 GB baseline, input
  devices and assistive technology, and the deferred gates 6.1b, 6.4c and 7.4c. All
  remain Blocked.
- A person drawing the sketches. All input is synthetic Qt pointer, wheel and widget
  input.
- Picking sketch entities on the canvas, the Tangent relation at a shared end point,
  and the mutation scenarios of CM5.e.3 on drawn sketches.
