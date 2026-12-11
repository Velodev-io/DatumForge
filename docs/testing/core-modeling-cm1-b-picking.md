# CM1 — Picking relation members on the canvas and conversion sources in the viewport: verification

Date: 11 December 2026. Branch: `review/cm1-b-picking-20261211`, from `main` at
`1120cc5` (after pull request #15 merged).
Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10, OCCT 7.9).
Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c and 7.4c
remain Blocked and were not run.

The behaviour is described in the
[picking decision](../decisions/core-modeling-cm1-picking.md). Artifacts are in
[artifacts/core-modeling/cm1-b-picking-20261211](artifacts/core-modeling/cm1-b-picking-20261211/),
with the repository and scratch paths replaced by `<repo>` and `<scratch>`.

## Status

| Kind | Outcome |
|---|---|
| Experiments | None; no Module 0 shortcut. |
| Production implementation | Canvas multi-selection, viewport edge and vertex picks, Convert Entities from the picks, Tangent in either pick order (`apps/desktop`, `src/render`). |
| Native verification | Pass on the available Mac at five Cocoa scales, synthetic Qt input. |
| Full acceptance | Blocked: the [limits](#limits) below, and the platform, device and resource gates. Rows CM-017, 018, 019, 022, 023, 029, 033 and 034 stay open. |

## What was missing

A survey before the change found:

- **Sketch canvas.** A click selected one entity. Relations with two or more members
  needed Ctrl/Shift selection in the PropertyManager entity list. The 3D sketch overlay
  is the same widget, with the same limit.
- **3D viewport.** One Face, Edge, Body, Component or Datum pick at a time. There was no
  vertex filter and no multiple pick.
- **Convert Entities.** Sources came only from the Support editor's object and role
  boxes, then Inspect, then a candidate chosen from a list.

## What was tested

`cm1.picking_native` (`tests/core_modeling/picking_native.cpp`) is new. Nothing is seeded.
No relation member is chosen from the entity list, and no source from the Support
editor's boxes. Every click goes to a screen position that the view computes from model
coordinates: `SketchView::screen` on the canvas, `Viewport::project` in 3D. The same
positions therefore work at every scale.

**`selectionLogic`** (also offscreen, no worker).
- The viewport's ids: an edge key drops `/segment/<i>`, and a vertex id round-trips its
  position. Malformed ids give no vertex.
- A standalone canvas with two points, a line and a third point:
  - Ctrl, Cmd and Shift clicks on entities emit `selectionToggled` with the clicked id,
    in order;
  - a Ctrl click on empty space emits nothing;
  - plain clicks emit `selected` with the line, then with nothing on empty space;
  - `setSelectedIds` keeps the highlighted selection in order.

**`canvasRelations`** (also offscreen). The plate of `cm1.spline_native` is drawn:
- four Spline clicks;
- a straight edge clicked onto the spline's ends;
- an extrusion of 10 mm.

Its top spline and straight edges are converted into a new sketch through the Support
editor's boxes. That is the existing path, which this slot does not test. In the new
sketch, a circle, two lines and three points are drawn with tool clicks. Then:
- A plain click on empty space clears the selection.
- Ctrl-clicks on a point and on a projected control point select both.
- A second Ctrl-click on the control point removes it, and a Shift-click adds it back.
  The canvas highlight holds both ids.
- Five relations are made with canvas picks only, each after a plain click on empty
  space:
  - Tangent: the circle, then the projected straight edge (circle first, see
    [the defects found](#defects-found));
  - Coincident: a point, then the projected straight edge;
  - Curve tangent: the drawn line, then the projected spline, with contact parameters
    A = 0 and B on the spline;
  - Horizontal: a point and the left projected control point;
  - Vertical: a point and the right projected control point.
- After Solve and Finish:
  - the Curve tangent operands are in pick order (line, spline), and the curves touch
    with parallel tangents (1e-9 m, sine 1e-8);
  - the circle's centre is one radius from the edge line (1e-9 m), and the point is on
    it;
  - the Horizontal and Vertical points line up with the control points;
  - the projected control points did not move (1e-15 m);
  - save and reopen keep the sketches unchanged.

**`viewportConversion`** (native sessions only; skipped offscreen). The same plate, in
the Isometric view:
- With the Edge filter, Ctrl-clicks on the projected middle of the top spline edge and
  of the top straight edge pick two edges.
- A second Ctrl-click on the straight edge removes it, and a third adds it back.
- With the new Vertex filter, a Ctrl-click on the top start vertex adds a third pick.
- Reference Geometry > Edit supports opens in Convert Entities. Its status reads "Added
  3 conversion source(s) picked in the graphics area", with three sources.
- With the target set to a new sketch, Preview and Apply convert them. The conversion
  has three exact sources, Edge, Edge and Vertex, all of the plate feature with
  topology tokens. The sketch holds one Spline, one Line and a Point at the vertex.
- The applied conversion used up the picks. A plain click on an edge then picks exactly
  that edge.

## Defects found

**Tangent in pick order.** The first offscreen run refused Tangent with "Tangent requires a line and
circular/elliptical curve, or two circular curves". The circle had been picked before
the edge. The stored relation keeps a line first, and only Coincident and Midpoint were
reordered. List picks never hit this, because the list is in entity order and the
converted edge comes first. `relationOperands` in `apps/desktop/SketchPanel.cpp` now puts
the line first for Tangent, so pick order no longer matters, as in SOLIDWORKS.

**A malformed edge id stopped the Support editor.** Falsification 6 below gave edge
picks a wrong topology token. Reference validation then threw inside the
`ModelingInputs` slot. The editor stayed at "Finding the exact edges and vertices…", and
the session reported the worker unavailable. `SupportEditor::addPicks` now catches that
error, so the pick counts as no longer in the model. The rerun of the same break reports
"Added 1 conversion source(s) … 2 pick(s) are no longer in the model."

## Results

| Check | Result |
|---|---|
| `cm1_picking_native`, Cocoa at 100, 125, 150, 175, 200 % | 5 of 5 functions (3 test slots plus init and cleanup) at each scale; the test checks the expected device pixel ratio |
| `cm1_spline_native`, Cocoa at 100–200 % (shares the relation UI) | 3 of 3 at each scale; run before the last two edits (clearing applied picks, the malformed-pick guard), which it does not use |
| `cm1.picking_native` offscreen | `selectionLogic` and `canvasRelations` pass; `viewportConversion` skipped (no 3D graphics) |
| Full suite, `ctest --preset macos-debug -j2` (`ctest.txt`) | 147 of 147 passed (724 s); `harness.deliberate_failure` is disabled by design |
| Clang static analysis of the seven changed `.cpp` files (`static-analysis.txt`) | Six without findings. `src/render/SketchView.cpp` has one finding, `cplusplus.NewDeleteLeaks` in Qt's `QMetaObject::invokeMethod` from `SketchView::event`. The same finding appears for `origin/main`'s unchanged file; this change does not touch that code. |
| Format, core-modeling, isolation, source, architecture and specification checks (`structural-checks.txt`) | Pass |
| Falsification (seven deliberate source changes, `falsification.txt`) | Six caught; one (7) not caught. See below. |

### Hosted CI

Pull request #16 ran the CI workflow on commit `37ce7bf` (Actions run 48764807329),
headless and without the hardware-only benchmark. All three systems passed on the first
attempt. The headless runs include `cm1.picking_native`, with `viewportConversion`
skipped because offscreen there are no 3D graphics. Viewport picking is therefore
verified on the available Mac only.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 146 of 146 | 835 s |
| macOS arm64 | 146 of 146 | 1,440 s |
| Windows x86_64 | 146 of 146 | 1,229 s |

### Falsification

Run on 11 December 2026. Each break was rebuilt and run once: offscreen for the canvas
breaks, and natively at 100 % for the viewport breaks. The source was restored
afterwards, and the restored build passed the five-scale native runs above.

1. A modifier click on the canvas selects instead of toggling (`SketchView`): both
   `selectionLogic` and `canvasRelations` fail.
2. Tangent keeps the click order (the line-first swap off): `canvasRelations` fails.
   The relation list refuses Tangent for the circle-then-edge picks.
3. A canvas toggle never removes (`SketchPanel::toggleEntity` always selects):
   `canvasRelations` fails at the removal check.
4. A modifier click in the viewport selects instead of toggling: `viewportConversion`
   fails at the pick count.
5. No vertex picks (the Vertex branch of `Viewport::pick` off): `viewportConversion`
   fails at the pick count.
6. An edge pick keeps the body prefix in its topology token (`SupportEditor::addPicks`):
   `viewportConversion` fails. The first run found the defect above (6a). After the
   guard, the editor adds one source and reports two picks as missing (6b).
7. Applied picks are not cleared (`DatumUI`): **not caught**. The test still found no
   picks after Apply, so something else also removed them in this run. That path was not
   identified. The explicit clear stays, and the test cannot tell the two apart.

## Coverage register

The rows that listed viewport picking as open now cite this record and the decision:
- CM-017 (Horizontal), CM-018 (Vertical), CM-019 (Coincident), CM-029 (Tangent) and
  CM-033 (Curve tangent) were exercised with canvas picks. Their open lists no longer
  name viewport picking.
- CM-022 (Concentric), CM-023 (Coradial) and CM-034 (Ellipse tangent) use the same
  picking, but were not picked natively here. Their open lists name a native
  canvas-picked run instead.

All rows stay open.

## Limits

- Converting a model edge picked while editing a sketch is not implemented (see the
  decision). Picks are made before Edit supports, which is window-modal.
- Face picks as conversion sources and silhouette edges are not offered.
- Hosted CI runs offscreen, where the 3D view has no OpenGL context. There,
  `viewportConversion` is skipped, so viewport picking is verified on the available Mac
  only.
- A vertex pick is an edge end in the display mesh. A vertex where no displayed edge
  ends cannot be picked.

## Not run

- Windows and Linux native sessions, macOS x86_64, the physical 8 GB baseline, input
  devices and assistive technology, and the deferred gates 6.1b, 6.4c and 7.4c. All
  remain Blocked.
- A person at the mouse. All input is synthetic Qt widget input.
