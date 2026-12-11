# CM1 — Relation rows CM-258 to CM-263: verification

Date: 11 December 2026. Branch: `review/cm1-c-relation-rows-20261211`, from `main` at
`28f2c77` (after pull request #16 merged).
Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10, OCCT 7.9).
Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c and 7.4c
remain Blocked and were not run.

The behaviour is described in the
[relation rows decision](../decisions/core-modeling-cm1-relation-rows.md). Artifacts are
in [artifacts/core-modeling/cm1-c-relation-rows-20261211](artifacts/core-modeling/cm1-c-relation-rows-20261211/),
with the repository and scratch paths replaced by `<repo>` and `<scratch>`.

## Status

| Kind | Outcome |
|---|---|
| Experiments | None; no Module 0 shortcut. |
| Production implementation | Line Horizontal/Vertical for two lines, converted lines as operands with the movable-geometry rule, version 5 conversions of datum planes and axes, Existing Relations with Delete and Delete All, Display/Delete Relations, the pop-up relation toolbar and Perimeter Circle (`apps/desktop`, `src/render`, `src/sketch`, `src/model`, `src/geometry/occt`, `src/persistence`). |
| Native verification | Pass on the available Mac at five Cocoa scales, with synthetic Qt input. The first five-scale run timed out once at 150 % ([below](#intermittent-timeout)). |
| Full acceptance | Blocked: the [limits](#limits) below, and the platform, device and resource gates. Rows CM-258 to CM-263 stay In progress. |

## What was tested

### `cm1.relation_rows` (new; `tests/core_modeling/relation_rows.cpp`)

Below the desktop. A marked disposable root is used for the store.

- **`contract`.** A version 5 conversion maps to `version` 5 with `curves` "Conic" and
  round-trips. It is refused when its version is 4, when it lacks the datum-line flag and
  when it lacks the conic flag. An edge-only conversion may still be version 5.
- **`datumGeometry`.** These conversions go through the worker's `geometry::convert`:
  - A plane at x = 10 mm, seen edge-on in an XY sketch, becomes a 100 mm Line along Y,
    through (10, −50) and (10, 50) mm.
  - The X axis, raised 5 mm in Y and 30 mm in Z, becomes a Line from (−50, 5) to
    (50, 5) mm.
  - The ids come from the source slots. Every end point is Fixed, and the output is
    deterministic.
  - Refused: a plane at 45° (`InvalidGeometry`), an axis normal to the sketch
    (`InvalidGeometry`), and a version 4 conversion with a plane source (`InvalidInput`,
    from the contract).
- **`perimeterCircle`.** The `sketch::createPerimeterCircle` cases:
  - three free clicks give the circle through them, with no relations;
  - clicks that are in a line, or repeated, are refused;
  - a click on a fixed point adds Coincident, and the solve puts the point on the circle;
  - clicks near the middles of a 60-80-100 mm triangle's sides give the inscribed circle
    (r = 20 mm at (20, 20) mm), with three Tangent relations, still tangent after the
    solve (1e-9 m);
  - clicks beyond the sides give the escribed circle below AB;
  - one line and two free clicks solve to a tangent circle;
  - three parallel lines are refused.
- **`store`.** A Principal YZ datum plane, a plane offset 10 mm from it, and the Principal
  X axis go through `SetModelSupports`, and a version 5 conversion projects the offset
  plane and the axis into a new sketch. The trace end points are at the expected places.
  Drawn lines are then made Parallel to the plane's trace, Collinear with the axis trace
  and Equal to it. They go back through `editSupportedSketches`, the desktop's path, and
  solve:
  - the upright line is vertical and 100 mm long;
  - the other line lies on y = 0;
  - the traces did not move.

  After save and reopen, the supports and sketches are unchanged and the manifest ends
  `;conversion-v4=1;conversion-v5=1`. A copy whose manifest lacks `;conversion-v5=1` is
  refused by `inspect` with `IncompatibleSchema`.

### `cm1.relation_rows_native` (new; `tests/core_modeling/relation_rows_native.cpp`)

In the NativeCM5 style:
- Nothing is seeded, and geometry is drawn with tool clicks.
- Every relation member is picked with a Ctrl-click on the canvas, at a position
  `SketchView::screen` computes. A plain click on empty space comes first.
- Relations are added from the PropertyManager list or the pop-up toolbar.

**`lineRelations`** (CM-258, CM-259, CM-260). On a plain sketch:
- two sloped lines are made Horizontal in one step;
- a line and a centerline are each made Vertical;
- two points are made Horizontal;
- lines are made Parallel, Perpendicular and Equal;
- a line is made Parallel and Equal to the centerline.

After Solve and Finish, each relation holds to 1e-9. The two-line Horizontal is stored as
one Horizontal per line. Save and reopen keep the relations.

**`projectedOperands`** (CM-258, CM-259, CM-260). Setup:
- A four-sided plate with a slanted side is drawn and extruded 10 mm.
- Reference Geometry makes a Principal YZ datum plane and a Principal X datum axis
  through the Support editor.
- Convert Entities projects four sources into a new sketch: the slanted top edge (exact
  choice inspected), the plane, the axis, and the plate sketch's top line (a line of
  another sketch). The conversion is version 5.
- The traces are 100 mm long, and the projected edge's ends are the drawn plate's
  corners.

Refusals, with the reason shown in the relation list:
- Horizontal on the projected edge alone ("cannot move");
- Parallel of the edge and the plane's trace, both converted ("cannot move");
- Horizontal of a drawn line and the slanted edge ("not horizontal cannot move").

Then, with canvas picks:
- Parallel, Perpendicular and Equal to the projected edge;
- Collinear with the plane's trace;
- Parallel to the axis trace;
- Horizontal with the axis trace;
- Vertical with the plane's trace;
- Collinear with the other sketch's line.

After the solve, the Existing Relations list of the flat line and the axis trace shows
three relations, all Satisfied. After Finish:
- each relation holds to 1e-9;
- the Equal line has the projected edge's length;
- the converted points did not move (1e-15 m);
- save and reopen keep the sketches unchanged, and the conversion stays version 5.

**`relationManagement`** (CM-261). Three lines with Horizontal, Parallel, Equal and
Vertical.
- **Existing Relations.** A plain canvas click on line one lists its Horizontal and
  Parallel as Satisfied.
- **Delete.** Deleting the Horizontal row removes one relation. Undo restores it and
  Redo removes it again.
- **Delete All.** On line two's selection, it removes Parallel and Equal and leaves the
  list empty and Delete All disabled. Undo restores them.
- **Display/Delete Relations.** The CommandManager command opens on line three's
  relations: Equal and Vertical. With All, it shows three rows with entities named as in
  the entity list, for example "Parallel | Line 3, Line 6 | Satisfied". Deleting the
  Equal row and pressing OK removes it. Delete All followed by Cancel changes nothing.
- **Result.** After Finish the sketch keeps Parallel and Vertical, and save and reopen
  keep two relations.

**`popupToolbar`** (CM-262).
- **Two lines.** After Ctrl-clicks on two lines and a rest, the toolbar shows Collinear,
  Parallel, Horizontal and Equal, but not Tangent or Merge. Its kinds equal the
  relation list's enabled rows for all 15 toolbar kinds. Make Collinear adds one
  relation and hides the toolbar.
- **Two points.** Make Horizontal, Make Vertical and Merge Points are offered, but not
  Parallel, and again the toolbar matches the list.
- **Moving away.** A 30 px move keeps the toolbar. A move of about 320 px hides it, and
  it stays hidden 700 ms later.
- **Moving pointer.** After a new pick, eight moves 100 ms apart show no toolbar. It
  appears once the pointer rests, and Make Horizontal applies.
- **Result.** After Finish the points are level, and the two lines are parallel and
  collinear.

**`perimeterCircle`** (CM-263). The Perimeter Circle tool:
- **Free clicks.** Three free clicks make no circle until the third, and the prompt
  reads "point 3 of 3" before it. The circle passes through the three click positions
  (1e-9 m) after the pixel rounding and snapping the canvas applies, and its radius is
  30 mm to within 3 pixels.
- **A point.** A click on a guide point adds Coincident, and the point is on the circle.
- **A triangle.** Clicks on the three sides of a drawn triangle make the inscribed
  circle, with three Tangent relations. Its radius equals 2 × area / perimeter of the
  triangle as drawn (1e-9 m), and is 20 mm to within 3 pixels.
- **Result.** Save and reopen keep the entities.

## Results

| Check | Result |
|---|---|
| `cm1_relation_rows_native`, Cocoa at 100, 125, 150, 175, 200 % | 7 of 7 functions (5 test slots plus init and cleanup) at each scale in the second run and in the third run, after the [Circle flyout fix](#hosted-ci). The test checks the expected device pixel ratio. The first run passed at four scales and timed out at 150 % (see below). The per-scale logs are from the third run. |
| `cm1.relation_rows` and `cm1.relation_rows_native` offscreen | Pass |
| Full suite, `ctest --preset macos-debug -j2` (`ctest.txt`), before the Circle flyout fix | 149 of 149 passed (771 s), including `cm1.relation_rows` and `cm1.relation_rows_native` (offscreen); `harness.deliberate_failure` is disabled by design |
| Clang static analysis of the eleven changed or new `.cpp` files (`static-analysis.txt`) | Ten without findings. `src/render/SketchView.cpp` has the one known finding, `cplusplus.NewDeleteLeaks` in Qt's `QMetaObject::invokeMethod` called from `SketchView::event`. The record of pull request #16 shows the same finding in `origin/main`'s file, and this change does not touch that function. |
| Format, core-modeling, isolation, source, architecture and specification checks (`structural-checks.txt`) | Pass |
| Falsification (13 deliberate source changes, `falsification.txt`) | 13 of 13 caught |

### Hosted CI

Pull request #17 ran the CI workflow on commit `2d05072` (Actions run 48779838850),
headless:
- **macOS arm64 and Windows x86_64:** passed.
- **Linux x86_64:** failed, with 147 of 148 passing. `module4.workspace` failed in
  `Workspace::layout`: "Smart Dimension is not visible in the Sketch tab at 1280x800".

This change caused the Linux failure. Its separate Perimeter Circle button made the
Sketch tab wider, and with the runner's fonts Smart Dimension no longer fitted. The
available Mac's fonts are narrower, so the local suite passed. As in SOLIDWORKS,
Perimeter Circle now shares the Circle button's flyout (`sketchCircleFlyout`). The Sketch
tab then has the same buttons before Smart Dimension as on `main`, and Display/Delete
Relations comes after it. `cm1.relation_rows_native` checks the flyout.

After the fix:
- `module4.workspace`, `parity.workspace`, `cm1.relation_rows` and
  `cm1.relation_rows_native` pass offscreen;
- `cm1_relation_rows_native` passes at the five Cocoa scales;
- the structural checks pass.

The full suite was not rerun locally after this fix.

The CI workflow then ran on commit `f102971` (Actions run 48787408554), headless and
without the hardware-only benchmark. All three systems passed. The headless runs include
`cm1.relation_rows` and `cm1.relation_rows_native` with all five slots.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 148 of 148 | 1,271 s |
| macOS arm64 | 148 of 148 | 1,387 s |
| Windows x86_64 | 148 of 148 | 1,282 s |

### Intermittent timeout

The first five-scale run on the restored build passed at 100, 125, 175 and 200 %. At
150 %, `projectedOperands` stopped making progress after the session started and hit
QtTest's 300 s function timeout. No warning was printed first
(`first-run-native-150-timeout.txt`). The test's waits are bounded at 15 s and print a
warning when they expire, so the process was probably blocked in a nested event loop,
such as a modal dialog that the test's modal handler did not catch. That is not
confirmed, and the cause was not found. `projectedOperands` was then run three more
times at 150 %, and all three passed in about 11 s. A second full five-scale run passed
at every scale; its logs are the per-scale artifacts. The timeout is recorded as an
open, intermittent native-test failure.

### Falsification

Run on 11 December 2026. Each break was rebuilt and run offscreen against the test slot
that covers it, then restored from a copy. After the last break, every anchor was checked
to be back exactly once. The restored build passed the native runs and the full suite
above.

1. Two lines are not a batch for Horizontal/Vertical: `lineRelations` fails. The
   relation list refuses the two-line Horizontal.
2. Selections of converted members only are accepted: `projectedOperands` fails at the
   refused Parallel of the edge and the plane's trace.
3. A slanted converted line may join Horizontal: `projectedOperands` fails at that
   refusal.
4. A plane's trace runs along the plane normal, in the worker: `cm1_relation_rows` fails
   ("Sketch coordinates must be finite and within 1 km"), and `projectedOperands` fails
   when the conversion does not apply.
5. A version 5 conversion is saved with the version 4 manifest: `cm1_relation_rows`
   fails ("Version 5 conversion reader manifest required").
6. Deleting relations is not remembered for Undo: `relationManagement` fails.
7. Existing Relations lists every relation, not the selection's: `relationManagement`
   fails at the row count.
8. Display/Delete Relations ignores its deletions on OK: `relationManagement` fails.
9. The toolbar offers every kind without validation: `popupToolbar` fails, because
   Tangent and Merge are offered for two lines.
10. The toolbar stays when the pointer moves away: `popupToolbar` fails.
11. The toolbar appears at once, with no wait for the pointer to rest: `popupToolbar`
    fails while the pointer is still moving.
12. Perimeter Circle adds no relations: both tests fail at the missing Coincident.
13. Perimeter Circle picks the tangent circle farthest from the clicks: both tests fail.
    The radius is 60 mm, an escribed circle, instead of 20 mm.

## Coverage register

Rows CM-258 to CM-263 now cite these tests, the decision and this record in their
evidence. Their `implementation_status` lists what passed and what is open. All six stay
In progress: per-variant acceptance and the cases below are open.

## Limits

- **SOLIDWORKS behaviour, not course text.** These follow SOLIDWORKS:
  - tangency of a Perimeter Circle to clicked lines;
  - the rule that a relation needs movable geometry;
  - the text labels of the pop-up toolbar, where SOLIDWORKS uses icons.
- **Traces.** Datum plane and axis traces are 100 mm segments, not infinite lines.
- **Lines of another sketch.** They act as lines only after Convert Entities.
- **Perpendicular with a centerline** (CM-259) was not run as a separate case.
- **The timeout.** The intermittent 150 % timeout above is not explained.

## Not run

- Windows and Linux native sessions, macOS x86_64, the physical 8 GB baseline, input
  devices and assistive technology, and the deferred gates 6.1b, 6.4c and 7.4c. All
  remain Blocked.
- A person at the mouse. All input is synthetic Qt widget input.
