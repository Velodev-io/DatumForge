# SolidWorks parity program (SP-A to SP-S) — evidence

Requested by the user on 4 December 2026 after the parity review. The plan and
phase status live in [task.md](../../task.md). Each phase is verified on the
available Mac (Apple Silicon, macOS, Qt 6.10.0, OCCT 7.9.2) only. Windows, Linux
and physical 8 GB acceptance remain Blocked as before.

## SP-A — one canonical Part history

`model::partHistory()` ([History.cpp](../../src/model/History.cpp)) projects every
Part history node into one ordered list without changing any stored format:

- Legacy features, modeling intents, datums, planar/3D sketches and derived curves
  share one list. Intents follow legacy features, as in `geometry::evaluateModeling`.
- Non-sketch nodes keep stored order (explicit support history when present).
  Each sketch is placed immediately before its first consumer; unused sketches
  follow at the end. Stored history cannot place a sketch relative to an intent,
  so it is not used to position sketches.
- A planar sketch consumed by a solid feature is nested under its first consumer.
- SolidWorks default names: Boss-Extrude/Cut-Extrude, Revolve/Cut-Revolve,
  LPattern, CirPattern, Plane, Axis, Sketch, 3DSketch. Stored placeholder names
  (`Feature`, `Sketch`, or the bare kind such as `Extrude`) display numbered labels.
- Malformed records fall back to stored order instead of throwing.

Test: `parity.history` (legacy order and nesting, naming, intent/support history,
safe fallback).

## SP-C — FeatureManager design tree

[FeatureTree.cpp](../../apps/desktop/FeatureTree.cpp) builds Part rows from SP-A:

- Part root shows the document name only; the header row is hidden.
- `Material <not specified>` (or the assigned material), Front/Top/Right Plane
  (XY/XZ/YZ), Origin, then history in rebuild order with nested profile sketches.
  Principal axes stay in the tree data for selection code but are hidden, as in
  SolidWorks. Document parameters move into an `Equations` folder.
- Right-click menu: Sketch (planes), Edit Sketch (sketches and the consuming
  feature), Edit Feature, Normal To and Hide/Show (datums), and
  Suppress/Unsuppress/Rename/Delete (legacy features, via the existing history panel).
- Tree visibility checkboxes are replaced by Hide/Show; hidden user datums are italic.
- New features default to the next SolidWorks name; new sketches are `SketchN`
  and 3D sketches `3DSketchN` (no space).

Not yet done (tracked in task.md): rollback bar; Suppress/Delete for CM5+
modeling intents (the history panel only supports legacy features).

Test: `parity.workspace` drives a real worker in a marked disposable root
(`cad-module9-parity-*`). It checks the visible tree rows, nesting, plane mapping,
context menus, and that Edit Sketch / Edit Feature open the right editors.
`datum_contracts` now reads hidden state from the row data instead of a checkbox.

## SP-E — SolidWorks look and controls

- Theme ([Theme.cpp](../../apps/desktop/Theme.cpp)): Fusion style with a light grey
  palette regardless of OS dark mode, CommandManager gradient with tabs beneath the
  buttons, blue tree selection. Setting `appearance/theme` to anything other than
  `SolidWorks` keeps the native style.
- Viewport ([Viewport.cpp](../../src/render/Viewport.cpp)): pale blue-to-white
  gradient; two-sided headlight shading with smooth normals per B-rep face; steel
  grey parts with black edges; hidden-line modes use a depth-only fill so the
  background stays visible; blue selection; origin axes and a lower-left X/Y/Z triad.
  Warnings are the only overlay text.
- Views match SolidWorks and are orthographic: Front looks down −Z, Top down −Y,
  Right down −X, Isometric from (+X, +Y, +Z). The earlier presets looked from below
  and from −X.
- Mouse: middle drag rotates, Ctrl+middle pans, Shift+middle zooms, wheel zooms,
  Alt+left rotates and Alt+Shift+left pans for trackpads. Right-drag no longer
  rotates; right-click selects and opens Zoom to Fit / View Orientation / Display
  Style / Section View / Measure / Appearance / Mass Properties.
- Heads-up View toolbar at the top of the graphics area: Zoom to Fit, standard
  views, Section View, selection filter and display style.
- Menu bar ([MenuBar.cpp](../../apps/desktop/MenuBar.cpp)): File, Edit, View,
  Insert (Boss/Base, Cut, Features, Pattern/Mirror, Reference Geometry, Curve,
  Annotations), Tools (Sketch Entities, Sketch Tools, Dimensions, Evaluate), Window,
  Help. Reference-scene and worker probes appear only under Tools > Developer in
  development builds; release builds omit them from menus.
- Commands use SolidWorks labels (Extruded Boss/Base, Revolved Boss/Base, Swept/
  Lofted Boss/Base, Hole Wizard, Linear/Circular Pattern, Cosmetic Thread, Sketch).
  New Extruded Cut and Revolved Cut commands open the same PropertyManager as a cut.
  An untouched default name follows the operation (Boss-Extrude2 ↔ Cut-Extrude2).
  Cut features show a cut icon in the FeatureManager.
- The Welcome page offers New / Open / Recover links bound to the same commands.

Tests: `module1.contracts` now drives the SolidWorks mouse scheme with modifier-
carrying events and checks that right-drag does not rotate and right-click emits the
shortcut-menu request. `parity.workspace` checks Extruded Cut naming, the menu bar
order, labels, absence of developer probes from File, and the Heads-up View toolbar.
Native framebuffer captures of Wireframe, Shaded and Shaded with edges were
inspected (`parity-viewport-*.png` under `CAD_ARTIFACT_DIR`).

Known limit: `QWidget::grab()` of the whole window does not recomposite the GL
triad drawn with QPainter; `Viewport::grabFramebuffer()` does.

## SP-B — Sketching in the 3D graphics area

- The sketch canvas ([SketchView](../../src/render/SketchView.cpp)) is a transparent
  child of the 3D viewport while a sketch is edited. The viewport is locked Normal To
  the sketch plane (`Viewport::lockToSketch`): centre and orthographic half-height
  follow the canvas (`half-height mm = 500 × canvas height / pixels-per-metre`), so
  sketch geometry lies exactly over the model.
- The canvas reports camera changes from `paintEvent` only when plane, centre, zoom or
  size actually change, so fit, wheel, pinch and pan gestures all stay in sync.
- Outside sketch editing a Part always shows the 3D graphics area (no 2D canvas), and
  accepted sketches that no feature absorbed are drawn in sketch blue
  ([SketchDisplay.cpp](../../apps/desktop/SketchDisplay.cpp)), display-only and not
  pickable. Absorbed profile sketches are hidden, matching the FeatureManager.
- Lighting is capped so a face seen head-on while sketching stays grey.

Not yet done: rotating while sketching (the overlay receives the mouse; done in SP-S),
picking sketches in 3D, 3D sketches and construction geometry in the 3D display, per-sketch
Hide/Show.

Test: `parity.workspace` checks that a Part opens in 3D, that only the unabsorbed
Sketch3 is drawn (4 lines), that Edit Sketch overlays the canvas on the viewport, and
that the 3D camera projects sketch points to the same pixels as the canvas (within
2 px) before and after zooming. Native captures `parity-sketch.png` and
`parity-sketch-window.png` were inspected.

## SP-D — PropertyManager pattern

- [FeaturePanel.cpp](../../apps/desktop/FeaturePanel.cpp) header: the page title is
  the SolidWorks command label for new features (follows Boss/Cut) or the feature
  name when editing; OK (green ✓) and Cancel (red ✕) sit beside it. The same
  `acceptFeatureButton` / `cancelFeatureButton` objects keep their behaviour.
- Automatic preview: every input change restarts a 600 ms single-shot timer; on
  timeout the panel previews if a command is active, the preview is stale, nothing
  is being committed and the worker is idle (otherwise it retries). A freshly opened
  page previews its default inputs the same way. `Update preview` remains for an
  immediate recompute.
- Measure, material density and the cosmetic-thread display toggle moved from the
  idle feature page to an `evaluationProperties` page shown while the Evaluate
  CommandManager tab is active. The page takes the worker-idle enabled state that
  it used to inherit from the feature panel.

Collapsible group boxes, unit-formatted values and Enter/Esc were added in SP-G
(below).

Test: `parity.workspace` checks the Cut-Extrude/Boss-Extrude header, that OK becomes
enabled from automatic preview alone (no explicit preview call), and that the
measure button lives on the Evaluate page rather than the feature page. Native
capture `parity-propertymanager.png` was inspected.

## SP-F — SolidWorks workflow evidence

`parity.workspace::solidWorksWorkflow` uses UI actions only; no model records are
injected:

1. New Part; right-click **Front Plane → Sketch**. The canvas overlays the viewport on
   the XY frame.
2. **Rectangle** tool, two clicks on the canvas; **Finish Sketch**.
3. **Extruded Boss/Base**: OK becomes available from the automatic preview; click OK.
   The FeatureManager shows `Boss-Extrude1 ▸ Sketch1` and the Model tab returns; the
   mesh has 6 faces.
4. Sketch again on Front Plane (inner rectangle), **Extruded Cut**, OK.
   `Cut-Extrude1 ▸ Sketch2`; the mesh gains faces.
5. After each feature, Isometric view, and the part must cover more than 3% of the
   framebuffer (pixels darker than any background shade). With `CAD_NATIVE_TEST` a
   missing OpenGL context fails the test; offscreen it is logged and only the model
   and visibility checks run.

Defects found by the workflow and fixed:
- New features defaulted their profile to the first sketch, so an Extruded Cut after
  a boss removed the whole body (`Empty or oversized surface result`). New drafts
  now use the latest sketch no feature has absorbed, as SolidWorks does.
- After OK/Cancel the left pane stayed on Properties; it now returns to the
  FeatureManager tree.

Native command:
`CAD_NATIVE_TEST=1 CAD_ARTIFACT_DIR=<dir> QT_QPA_PLATFORM=cocoa build/macos-debug/parity_workspace`
(writes `parity-workflow.png` and `parity-workflow-window.png`; inspected: a
60 × 40 × 10 mm plate with a 20 × 20 mm through cut in isometric view).

## SP-G — PropertyManager completion (round two)

- Group boxes: the Extrude/Revolve rows are regrouped into SolidWorks PropertyManager
  groups (From, Axis of Revolution, Direction 1, Direction 2, Thin Feature, Selected
  Contours, Feature Scope). Each group has a header button (`groupHeader(title)`)
  with an arrow that collapses or expands its rows. A header is shown only when the
  active command uses at least one of its rows; collapsing remembers which rows the
  command wanted, so expanding restores exactly those. Other commands keep their
  flat rows, except that shared rows (target body, surface offset) appear under
  Feature Scope / Direction 1.
- Values: feature number fields keep 8-decimal precision for the stored value but
  display at least two decimals without trailing zeros, with the document length
  unit (`10.00 mm`) or a degree sign on angles.
- Keys: Enter in the PropertyManager accepts (or computes the stale preview first if
  OK is not yet available) and Esc cancels the command.

Test: `parity.workspace::featureManagerTree` checks depth text `…mm` without eight
decimals, which group headers a Cut-Extrude shows (no Axis of Revolution), that
collapsing Direction 1 hides Depth and expanding restores it, and that Esc cancels.
`solidWorksWorkflow` now accepts its Extruded Cut with the Enter key. Native capture
`parity-propertymanager.png` was inspected.

## SP-H — sketches in the graphics area: selection and Hide/Show

- [Viewport](../../src/render/Viewport.cpp) keeps the owning sketch id for every
  displayed sketch segment. `pickSketch(pos)` returns the sketch whose curves pass
  within 6 px of the cursor; a left click on sketch curves highlights that sketch in
  the selection colour and emits `sketchPicked` instead of a face selection (except
  under the Datum selection filter). Picking does not test occlusion by the body.
- The FeatureManager follows: clicking a sketch in 3D selects its tree row, and
  selecting a sketch row highlights it in 3D. Right-click on sketch curves adds
  **Edit Sketch** and **Hide** ahead of the view commands.
- Hide/Show on a FeatureManager sketch row now toggles the sketch curves in the
  graphics area (it used to toggle the sketch's plane). Sketches no feature has
  absorbed are shown by default; absorbed profile sketches are hidden until shown.
  The state is per document for the session; it is not saved with the part.

- Fix to SP-B found while verifying: the sketch overlay told the 3D view about camera
  changes only from its paint event, so the registered Normal To view could lag when
  no repaint arrived. The native `featureManagerTree` zoom-registration check failed
  in 1 of 4 runs on the committed SP-G code and 2 of 3 runs with SP-H. `SketchView`
  now reports camera changes from fit, zoom, pan, gesture and resize as well as
  paint; 6 consecutive native runs then passed.

- Test robustness: `menuFor` in `parity.workspace` now polls for the context menu
  instead of reading it after a fixed 50 ms, and `featureManagerTree` waits for the
  worker to settle after selecting a plane before opening the feature menu. Under
  `-j4` load the menu had once been read while the worker was still busy, with Edit
  Feature disabled.

Test: `parity.workspace::sketchPickingAndVisibility` sketches a rectangle on the
Front Plane, checks `pickSketch` on an edge and off the curves, clicks the edge
(tree row and highlight follow), clears with an empty click, hides and shows the
sketch from the tree, and after an Extruded Boss shows the absorbed Sketch1 again.

## SP-I — Suppress and Delete for modeling intents

Decision record: [sw-parity-intent-suppression.md](../decisions/sw-parity-intent-suppression.md).

- Format: a suppressed intent is stored as intent version 2 with `suppressed: true`;
  active intents are unchanged. Files holding one need reader rank 15
  (`;intent-suppression=1`); a lower manifest is refused on open.
- Rebuild: suppressed intents produce no geometry; a modified target body passes
  through unchanged. An edit that would leave a later feature unbuildable is refused
  by the worker and the accepted revision is kept.
- FeatureManager: Suppress/Unsuppress and Delete… (with confirmation) on intent rows;
  Edit Feature is disabled on suppressed intents; refused changes open a "Rebuild
  error" message and the accepted part is redisplayed (no stale banner).
- Fixes found while verifying: tree actions requested while row selection had
  started background worker work were silently dropped (now deferred until idle);
  the viewport status banner overlapped the Heads-up toolbar (now placed beneath it);
  SP-G's `showUnits` duplicated the existing length suffixes, so length fields
  alternated between `mm` and ` mm` (it now only adds degree signs).

Tests:
- `parity.suppression` (new, project store in marked disposable roots): parse rules
  for versions 1/2; suppress a through cut (plate volume restored, provenance shape),
  undo/redo; suppressing the boss alone is refused with revision and state unchanged;
  suppressing boss and cut together gives an empty part; save writes rank 15, reopen
  restores the suppressed state, and a forged lower manifest is refused; delete the cut
  (undoable) and refusal to delete the boss under it.
- `parity.workspace::suppressAndDeleteModelingFeatures`: through the FeatureManager
  menu: Suppress → 6-face plate and greyed row, Edit Feature disabled; Unsuppress;
  refused Suppress of Boss-Extrude1 (message, same revision, display current again);
  Delete… with confirmation removes Cut-Extrude1 and releases Sketch2.
  Native captures `parity-suppressed.png` and `parity-suppress-refused.png` were inspected.

## SP-J — Parent/child for Suppress, Unsuppress and Delete

Decision record: [sw-parity-parent-child.md](../decisions/sw-parity-parent-child.md).

- `features::IntentEdits` decides parents and children from intent references and the
  accepted kernel provenance. A later intent is a child if it uses topology that the earlier
  intent generated or modified, or a body that the earlier intent created.
- Suppress takes children along. Unsuppress brings back needed parents. Unsuppress with
  Dependents also restores children.
- Delete shows a Confirm Delete dialog that lists dependent and absorbed features, with
  "Delete child features" (on by default when there are children) and "Delete absorbed
  features" options. Uses that do not need the deleted feature's own result move to the
  stage it modified.
- No format change. Edits go through `SetModelSupports` and the worker still refuses
  anything that fails to rebuild.

Tests:
- `parity.suppression`, extended. It builds a plate, a hole cut, a fillet on the hole's
  edge, a second hole on the filleted body, and a fillet on an outer plate edge picked on
  the second hole's stage. The worker accepts every computed edit:
  - Suppressing the cut also suppresses only the hole fillet.
  - Suppressing the second hole suppresses nothing else.
  - Unsuppressing the fillet brings back the cut.
  - Suppressing the boss suppresses all four features; Unsuppress restores only the boss,
    and Unsuppress with Dependents restores all.
  - Deleting the cut without children lists the fillet and is refused. With children, it
    removes the fillet and moves the second hole onto the plate; the cut's sketch is
    reported as absorbed.
  - Deleting the second hole moves the outer fillet's body and edge onto the fillet's stage.
- `parity.workspace::suppressAndDeleteModelingFeatures`, reworked. All steps go through the
  FeatureManager menu:
  - Suppressing the boss suppresses the cut too, and the part is empty.
  - Unsuppressing the cut brings back the boss.
  - Confirm Delete on the boss lists Cut-Extrude1. Clearing "Delete child features" gives
    the "Cannot delete" message, keeps the revision and shows the part as current.
  - Deleting the cut lists Sketch2 as absorbed and keeps it.
  - Deleting the boss with "Delete absorbed features" removes Sketch1.
  - The native captures `parity-suppressed-children.png`, `parity-delete-refused.png` and
    `parity-confirm-delete.png` were inspected.

## SP-K — Rollback bar

Decision record: [sw-parity-rollback-bar.md](../decisions/sw-parity-rollback-bar.md).

- A FeatureManager rollback bar sits above the first rolled-back feature, or at the end.
  Rolled-back features are greyed, not rebuilt and cannot be edited.
- Rollback is available from a feature's menu. The bar's own menu has Roll Forward, Roll
  to Previous and Roll to End, and the bar can be dragged.
- New features go in above the bar, and later features on the same body move onto the new
  stage.
- Storage is intent version 2 with `rolled_back: true`, behind reader rank 16
  (`;rollback=1`). Rolled-back intents must form the end of the list.

Tests:
- `parity.suppression`, extended:
  - Encoding: rolled back alone and combined with suppressed; a `false` flag is refused;
    `rolled_back` is refused in a version 1 intent.
  - `rollIntents`/`rollbackPosition`.
  - A rolled-back cut leaves the plate, with empty provenance outputs. An active intent
    after a rolled-back one is refused.
  - `insertIntent` puts a new cut above the bar and moves the rolled-back cut onto the new
    stage. Roll to end then gives both holes; without the move, rolling forward is refused.
  - Save writes rank 16, reopen keeps the bar, and a forged lower manifest is refused.
- `parity.workspace::rollbackBar`, native:
  - Rollback on Cut-Extrude1 moves the bar above it and the part shows 6 faces.
  - Edit Feature is disabled on the rolled-back feature.
  - A new Extruded Cut lands above the bar.
  - Roll to End, Roll to Previous and Roll Forward each work.
  - Dragging the bar onto Cut-Extrude1, and below the last row, works.
  - The capture `parity-rollback.png` was inspected.

## SP-L — Stored feature names and Rename

Decision record: [sw-parity-feature-names.md](../decisions/sw-parity-feature-names.md).

- Rename (F2 or the menu) edits modeling feature and sketch names in place. An empty name
  or one already in use (case ignored) is refused; Esc cancels.
- Inserting above the rollback bar or deleting never renumbers another feature.
- A name is stored only when it differs from the tree-order name. Storage is intent
  version 2 with `name`, behind reader rank 17 (`;feature-names=1`).

Tests:
- `parity.names`:
  - Encoding: a name alone and with suppressed/rolled back. Empty, padded, over-long and
    non-text names are refused, and so is `name` in a version 1 intent.
  - `keepFeatureNames`:
    - appending stores nothing;
    - after a delete, Cut-Extrude2 keeps its name;
    - an insert above the bar gives Cut-Extrude2 above the rolled-back Cut-Extrude1;
    - renaming stores the name, and renaming back removes it;
    - a name equal to the kind is shown as stored.
  - Store: a name does not change the rebuild and survives suppression. The worker
    refuses a blank name with the revision kept. Save writes rank 17, reopen keeps the
    name, and a forged lower manifest is refused.
- `parity.workspace::renameFeatures`, native:
  - F2 edits Cut-Extrude1 in place, and the new name is stored.
  - Renaming from the menu to a name in use is refused, and Esc cancels.
  - A profile sketch is renamed.
  - After deleting the renamed cut, Cut-Extrude2 keeps its name. Renaming it back to
    the tree-order name stores nothing, and Undo restores it.
  - The capture `parity-rename.png` was inspected.
- `parity.workspace::rollbackBar` now expects creation-order names after the insert above
  the bar.

## SP-M — Parent/Child Relationships dialog

Decision record: [sw-parity-parent-child-dialog.md](../decisions/sw-parity-parent-child-dialog.md).

- Parent/Child... on feature, sketch, curve, datum and principal plane rows opens a
  read-only dialog of parents and children (`model::parentChild`).
- Topology parents come from accepted provenance. Whole-body parents are the body's
  creator, and sketches without a support have their principal plane as parent.

Tests:
- `parity.relations` (SP-J's fillet chain through the store, real provenance):
  - The boss has the plate sketch as parent and all four later features as children.
  - The cut's only child is the fillet on its edge. The second hole uses only the body,
    and the outer fillet's edge comes from the boss.
  - The Front Plane's children are the three sketches.
  - Without provenance, the named stage is the parent.
- `parity.workspace::parentChildDialog`, native: the dialog contents for Cut-Extrude1,
  Boss-Extrude1, Sketch1, Front Plane and Top Plane. The capture
  `parity-parent-child.png` was inspected.

## SP-N — Hide/Show kept between sessions

Decision record: [sw-parity-display-state.md](../decisions/sw-parity-display-state.md).

- Hide/Show on sketches, datums and principal planes is kept per document in the user's
  settings (`display/<document id>`, only the choices that differ from the defaults).
  The choices survive saving, closing and restarting. They are not written to the
  project file and change no revision.

Tests:
- `parity.workspace::hideShowPersists`, native:
  - Sketch1 is hidden and Front Plane shown. The revision is unchanged, and only these
    two choices are stored.
  - After saving and closing, a new main window with the same settings file opens the
    project: Sketch1 is still hidden, and Front Plane is still shown in the FeatureManager
    and in the Datums browser.
  - Showing Sketch1 and hiding Front Plane again removes the settings entry.
  - The capture `parity-hide-show-kept.png` was inspected.
  - With the application changes stashed, the test fails (red check).
- `cm4.datum_contracts` (document switch, worker restart, revision kept) still passes.

## SP-O — Sketch picking respects the part

Decision record: [sw-parity-sketch-occlusion.md](../decisions/sw-parity-sketch-occlusion.md).

- A click selects a sketch only where its curves are visible. Behind the part, the
  click goes to the face in front. Curves on a visible face stay pickable.
- `Viewport::pickSketch` casts the view ray through the candidate curve point and
  compares it with the nearest displayed triangle. Face picking now uses the same ray
  helpers and is unchanged.

Tests:
- `parity.workspace::sketchPickingOcclusion`, native:
  - A boss is extruded from Sketch1, and Sketch2 lies on the Front Plane inside the
    profile.
  - Seen from the side the boss grew toward, Sketch2's edge is not picked, and a click
    there selects a face.
  - Seen from the other side (Normal To a frame looking along +Z), the edge lies on
    the visible face and is picked.
  - The capture `parity-sketch-occlusion.png` was inspected.
  - With the viewport change stashed, the test fails: the hidden sketch is picked
    (red check).

## SP-P — Parent/child for history features

Decision record: [sw-parity-history-features.md](../decisions/sw-parity-history-features.md).

- History (Module 5) feature rows get the SP-J menu:
  - Suppress takes dependents along.
  - Unsuppress brings back the parents a feature needs.
  - Unsuppress with Dependents also restores its dependents.
  - Delete... lists dependents and offers "Delete child features".
- Parents and children come from the history engine's graph (`evaluation::Plan`): the
  source feature, the body's creator, and the previous change of the same body.

Tests:
- `parity.history::historySuppression`, on the Module 4 B1 chain:
  - Suppressing the hole takes Hole X, Hole Y and Hole XY along.
  - Unsuppressing Hole X restores only the hole.
  - Unsuppressing Hole Y with dependents also restores Hole XY.
  - Hole XY alone brings back Hole Y, the previous change of its body.
  - A missing feature is refused.
- `parity.workspace::historyFeatureParentChild`, native, through the FeatureManager menu:
  - The same Suppress and Unsuppress steps, with the part never stale.
  - Deleting Hole Y without its child is refused with the revision kept. With "Delete
    child features", Hole Y and Hole XY go, and Undo restores them.
  - `parity-history-delete.png` was inspected.
  - With the application changes stashed, the test fails (red check).

## SP-Q — Suppress for sketches, curves and datums

Decision record: [sw-parity-support-suppression.md](../decisions/sw-parity-support-suppression.md).

- Sketch, 3D sketch, curve, plane and axis rows get Suppress, Unsuppress and Unsuppress
  with Dependents.
- Children go with a suppressed item; Unsuppress brings back the parents it needs. Feature
  Suppress and Unsuppress use the same rules across supports and features
  (`model::suppressPart` / `unsuppressPart`).
- The support model stores a `suppressed` list (reader rank 18, `;support-suppression=1`).
  The worker skips those supports while rebuilding.

Tests:
- `parity.support_suppression` (new), on a plate boss, a hole cut from a sketch on datum
  P0, datum P1 offset from P0 and a sketch on P1:
  - Suppressing P0 takes the hole sketch, P1, the sketch on P1 and the cut. Unsuppressing
    the sketch on P1 brings back P1 and P0 only; P0 with dependents restores everything.
  - Suppressing the plate sketch takes the boss and the cut. Unsuppressing the cut
    brings back the boss and the sketch.
  - On definitions only: suppressing the boss takes a curve projected onto its face, and
    unsuppressing the curve brings the boss back.
  - Encoding: written only when used; empty, unknown, repeated, non-text and feature ids
    are refused; removing a sketch removes it from the list.
  - Store: the rebuild skips suppressed datums (no plane geometry), the volume drops to the
    plate's, and models that still use a suppressed support are refused with the revision
    kept. A saved file carries rank 18 and reopens suppressed; with the token removed from
    the manifest, open is refused.
- `parity.workspace::suppressSketches`, native, through the FeatureManager menu:
  - Suppressing an unused sketch greys it, stops drawing it and leaves the part unchanged;
    its menu then offers Unsuppress and disables Edit Sketch, with no Hide/Show.
  - Suppressing the boss's profile sketch suppresses the boss (no faces). Unsuppressing
    the boss brings back its sketch. Undo restores the previous state.
  - `parity-sketch-suppressed.png` was inspected.
- Red checks: without the worker skip, the store test fails on the datum geometry check.
  Without the tree flag, the store test and the native case fail.

## SP-R — Rolling back sketches, curves and datums

Decision record: [sw-parity-support-rollback.md](../decisions/sw-parity-support-rollback.md).

- The rollback bar goes above any history row; every row below it is rolled back (not
  rebuilt or drawn, editing disabled). Rolled-back rows follow the others in the tree.
- The support model stores a `rolled_back` list (reader rank 19, `;support-rollback=1`).
  `model::rollPart` computes the rows below the bar from the tree order.

Tests:
- `parity.support_rollback` (new), on the SP-Q part:
  - Rolling back to the cut takes its sketch and the later unused sketch. Rolling back to
    P1 takes every feature and sketch after it. A nested profile sketch stands for its
    feature, and Roll to End clears everything.
  - A sketch made with the bar up is listed above it; after Roll to End unused sketches
    follow the features.
  - The two outputs of an offset datum roll back together, and the bar moves to the first.
  - A history feature cannot be rolled back; a later sketch can. Unknown rows are refused.
  - Encoding: written only when used; empty, unknown, repeated and non-list values are
    refused; removing a sketch removes it from the list.
  - Store: the cut and then the boss stop rebuilding, P1 has no geometry, a model that
    uses a rolled-back sketch is refused with the revision kept. A saved file carries
    rank 19 and reopens with the bar in place; with the token removed from the manifest,
    open is refused.
- `parity.workspace::rollbackSketches`, native, through the FeatureManager:
  - Rollback on an unused sketch puts it below the bar and stops drawing it; Edit Sketch is
    disabled. Rollback on the boss empties the part; Roll Forward rebuilds the boss only.
  - A sketch made with the bar up is above the bar and drawn. Roll to End, then dragging
    the bar above Sketch2, rolls back both sketches; Undo rolls forward again.
  - `parity-rollback-sketches.png` was inspected.
- `parity.support_suppression` now shares the part fixture (`tests/parity/PartFixture.hpp`).
- Red checks: without the worker skip, the store test fails on the datum geometry check;
  without the tree ordering, it fails on the row order; without the FeatureManager change,
  the native case finds no Rollback on a sketch.

## SP-S — Rotating the view while sketching

Decision record: [sw-parity-rotate-sketch.md](../decisions/sw-parity-rotate-sketch.md).

- In an active sketch, middle drag (or Alt+left drag) rotates, Ctrl+middle pans,
  Shift+middle zooms, and arrow keys rotate 15 degrees. The standard views orient the view
  and Normal To (Ctrl+8) returns to the sketch plane.
- The canvas keeps a camera rotation relative to the plane. Drawing and picking go through
  the orthographic plane-to-screen map, and clicks land on the plane point under the
  cursor. The 3D view follows the canvas camera frame. With the view Normal To, the
  mapping is exactly the earlier one.

Tests:
- `parity.workspace::rotateWhileSketching` (new), native, on a part with a boss:
  - A new sketch on Front Plane starts Normal To and registered with the 3D view.
  - Middle drag rotates: the plane normal now shows on screen, and canvas and 3D view
    still project three plane points to the same pixels. The Right arrow turns the
    screen right axis by exactly 15 degrees.
  - In the rotated view, `local` and `screen` round-trip, the plane point under a pixel
    is projected by the 3D view to that pixel, and a rectangle and a circle are drawn by
    mouse. The circle rim and a rectangle edge are picked; the empty middle is not.
  - Alt+left drag rotates without starting a rectangle. Ctrl+middle drag pans without
    rotating.
  - Isometric orients the camera to the standard isometric axes, Front on the Front
    Plane sketch is exactly Normal To, and Ctrl+8 returns to Normal To.
  - After Finish, the stored sketch has the rectangle corners and circle centre and
    radius at the plane points clicked in the rotated view. Edit Sketch starts Normal To
    again.
  - `parity-sketch-rotated.png` was inspected.
- Red check: without the main-window change (the 3D view follows the canvas camera
  frame), the new case fails when it checks that the 3D view rotated with the sketch.
- Fix found while verifying: the first full CTest run (offscreen) failed the new case at
  its last step, Edit Sketch on Sketch2. The menu had selected the row, which started
  worker work, and `editTreeItem` returned without opening the editor while it ran. The
  failure repeated in three offscreen runs. Edit Sketch, Edit Feature and double-click
  edits now wait for the worker and then open the editor (`deferredEdit`). With the fix,
  all 16 offscreen cases pass.

## Program status

Production implementation on macOS for SP-A to SP-S, with native verification on
this Mac only. Windows, Linux and the physical 8 GB baseline are unverified and
remain Blocked, as do the deferred gates 6.1b, 6.4c and 7.4c. Open items are listed
per phase in [task.md](../../task.md). This is not full acceptance.

## Verification run (4 December 2026)

| Check | Result |
|---|---|
| Full CTest suite (124 enabled, incl. `module11.benchmarks`) | 123 passed; `cm3.completion` failed |
| `cm3.completion` | Pre-existing intermittent failure in `fullyDefineGroups(Slot)`: it also failed on the untouched baseline, and passed 4 of 5 isolated reruns. Not touched by this work. |
| `parity.workspace` native (Cocoa, OpenGL 3.3 core) | Passed; screenshot inspected |
| Pinned clang-format 21.1.8 | Pass |
| Clang static analysis, 11 changed translation units | Pass, no warnings |
| **SP-E** full CTest suite (124 enabled, incl. `module11.benchmarks`) | 124 passed (two complete runs; `cm3.completion` passed both times) |
| SP-E UI subset after final analyzer fix (module1, parity, module4.workspace, cm9.ui, module9) | 8 of 8 passed |
| SP-E `parity.workspace` native (Cocoa, OpenGL 3.3 core) | Passed; window and per-mode viewport captures inspected |
| SP-E pinned clang-format 21.1.8, architecture check, spec check | Pass |
| SP-E Clang static analysis, 12 changed translation units | Pass after removing a redundant `QActionGroup` (leak false positive) |
| **SP-B** full CTest suite (124 enabled, incl. `module11.benchmarks`) | 124 passed |
| SP-B sketch/UI subset after the final one-line change (module1/3/4/9, cm3–cm9, parity) | 72 of 72 passed |
| SP-B `parity.workspace` native (Cocoa, OpenGL 3.3 core) | Passed; 3D and sketch-overlay captures inspected |
| SP-B pinned clang-format, architecture check, spec check | Pass |
| SP-B Clang static analysis, 7 changed translation units | Pass (queued `invokeMethod` replaced by a direct emit) |
| **SP-D** full CTest suite (124 enabled, incl. `module11.benchmarks`) | 124 passed |
| SP-D feature subset rerun for auto-preview timing (module4, cm4–cm9, parity) | 52 of 52 passed |
| SP-D `parity.workspace` native (Cocoa, OpenGL 3.3 core) | Passed; PropertyManager capture inspected |
| SP-D pinned clang-format, architecture check | Pass |
| SP-D Clang static analysis, 4 changed translation units | Pass |
| **SP-F** full CTest suite (124 enabled, incl. `module11.benchmarks`) | 124 passed |
| SP-F `parity.workspace` native (Cocoa, OpenGL 3.3 core), 5 cases incl. workflow | Passed; workflow captures inspected |
| SP-F `parity.workspace` offscreen | Passed (framebuffer check logged as native-only) |
| SP-F pinned clang-format, architecture check, spec check | Pass |
| SP-F Clang static analysis, 3 changed translation units | Pass |
| **SP-G** full CTest suite (124 enabled, incl. `module11.benchmarks`), 5 December 2026 | 124 passed |
| SP-G `parity.workspace` native (Cocoa, OpenGL 3.3 core) | Passed; PropertyManager capture with group headers and `10.00mm` inspected |
| SP-G pinned clang-format, architecture check, spec check | Pass |
| SP-G Clang static analysis, 2 changed translation units | Pass |
| **SP-H** full CTest suite, `-j3` (124 enabled, incl. `module11.benchmarks`) | 124 passed |
| SP-H full CTest suite, `-j4` (two runs) | 123 passed; `module11.benchmarks` hit its 600 s timeout both times while every long test ran 20–45% slower than in the SP-G run (machine load) |
| `module11.benchmarks` alone: SP-G baseline vs SP-H | 456 s vs 460 s (an earlier SP-H run took 554 s; treated as variance, not a regression) |
| SP-H `parity.workspace` native (Cocoa, OpenGL 3.3 core), 6 cases | Passed 9 consecutive runs after the camera-sync fix; `parity-sketch-shown.png` inspected |
| SP-H `parity.workspace` under `-j4` load (parity, module4, cm9; 14 runs) | One early failure before the `menuFor` popup polling and idle wait; none after |
| SP-H pinned clang-format, architecture check, spec check | Pass |
| SP-H Clang static analysis, 6 changed translation units | Pass |
| **SP-I** full CTest suite, `-j3` (125 enabled incl. new `parity.suppression` and `module11.benchmarks`) | 125 passed |
| SP-I modeling/store/parity subset (cm*, module2/5/10, parity), `-j4` | 81 of 81 passed |
| SP-I `parity.workspace` native (Cocoa, OpenGL 3.3 core), 7 cases | Passed; suppression captures inspected |
| SP-I pinned clang-format, architecture check, spec check | Pass |
| SP-I Clang static analysis, 10 changed translation units | Pass |
| **SP-J** full CTest suite, `-j3` (125 enabled, incl. `module11.benchmarks`) | 125 passed |
| SP-J `parity.suppression` (parent/child chain through the project store) | Passed; the worker accepted every computed edit and refused the delete without children |
| SP-J `parity.workspace` native (Cocoa, OpenGL 3.3 core), 7 cases | Passed (two runs); children/refusal/Confirm Delete captures inspected |
| SP-J pinned clang-format, architecture check, spec check | Pass |
| SP-J Clang static analysis, 4 changed translation units | Pass |
| **SP-K** full CTest suite, `-j3` (126 enabled, incl. `module11.benchmarks`) | 124 passed. `parity.workspace` failed because `featureManagerTree` listed the new bar row (test fixed to skip it and to check that the bar is the last row). `module11.benchmarks` timed out at 600 s under `-j3` load. |
| SP-K `module11.benchmarks`, run alone | Passed (482.5 s) |
| SP-K `parity.suppression` and `parity.workspace` (offscreen) after the fix | Passed |
| SP-K `parity.workspace` native (Cocoa, OpenGL 3.3 core), 6 cases | Passed; `parity-rollback.png` and the workflow window (bar below the last feature) inspected |
| SP-K pinned clang-format, architecture check, spec check | Pass |
| SP-K Clang static analysis, 10 changed translation units | Pass |
| SP-K full CTest suite rerun, `-j2`, on the committed change (126 tests, 125 enabled, incl. `module11.benchmarks`) | 125 passed |
| **SP-L** full CTest suite, `-j2` (127 tests, 126 enabled, incl. `module11.benchmarks` and the new `parity.names`) | 126 passed |
| SP-L `parity.names`, `parity.history`, `parity.suppression` | Passed |
| SP-L `parity.workspace` native (Cocoa, OpenGL 3.3 core), 7 cases | Passed in two complete runs. In the first two-slot run, `rollbackBar` failed once while drawing its third sketch (`rectangleOnFront`); it then passed alone, natively and offscreen, and in both complete runs. `renameFeatures` first failed because a full refresh cleared the "already in use" notice; fixed by restoring only the edited row. `parity-rename.png` inspected. |
| SP-L pinned clang-format, architecture check, spec check | Pass |
| SP-L Clang static analysis, 7 changed translation units | Pass |
| **SP-M** full CTest suite, `-j2` (128 tests, 127 enabled, incl. `module11.benchmarks` and the new `parity.relations`), first run | 126 passed; `cm3.completion` failed in `fullyDefineGroups(Slot)`, the intermittent failure recorded on 4 December |
| `cm3.completion` root cause | PlaneGCS sorts unknowns by memory address, so a sketch with a redundant constraint could be solved with different round-off on two identical calls (for example x = 3.06e-19 or exactly 0). Fixed in `sketch::solveLocal`: the unknowns now live in one array in declaration order. Under 10-way load the old build failed about 1 run in 35; the fixed build passed 600 runs, and all 2,200 paired Fully Define results were bit-identical. See [the CM3 record](core-modeling-cm3-completion.md#follow-up--deterministic-solver-order-5-december-2026). |
| **SP-M** full CTest suite, `-j2`, with the solver fix | 127 of 127 enabled passed (552.9 s), including `cm3.completion` |
| SP-M `parity.relations` | Passed |
| SP-M `parity.workspace` native (Cocoa, OpenGL 3.3 core), 8 cases | Passed in two complete runs; `parentChildDialog` passed again after its rows were created without a parent (static-analysis fix). `parity-parent-child.png` inspected. |
| SP-M pinned clang-format, architecture check, spec check | Pass |
| SP-M Clang static analysis, 4 changed translation units and `src/sketch/Solver.cpp` | Pass. A reported leak of `new QTreeWidgetItem(group, ...)` was a false positive; rows are now created without a parent and added with `addChild`. |
| **SP-N** full CTest suite, `-j2` (128 tests, 127 enabled) | 127 passed (521.8 s) |
| SP-N `parity.workspace` native (Cocoa, OpenGL 3.3 core), 9 cases | Passed in two complete runs. The first save in `hideShowPersists` targeted the session's own work root and was refused; the test now saves to a separate marked directory. With the application changes stashed the new case fails (red check). `parity-hide-show-kept.png` inspected. |
| SP-N `cm4.*` and `parity.*` CTests | 18 of 18 passed |
| SP-N pinned clang-format, architecture check, spec check | Pass |
| SP-N Clang static analysis, 4 changed translation units | Pass |
| **SP-O** full CTest suite, `-j2` (128 tests, 127 enabled) | 127 passed (531.9 s) |
| SP-O `parity.workspace` native (Cocoa, OpenGL 3.3 core), 10 cases | Passed in two complete runs. A first pair of runs had a missing capture directory, so every screenshot save failed; rerun with the directory created. With the viewport change stashed the new case fails (red check). `parity-sketch-occlusion.png` inspected. |
| SP-O picking-related CTests (`module1.*`, `module4*`, `cm4*`, `cm9*`, `parity*`, section) | 31 of 31 passed |
| SP-O pinned clang-format, architecture check, spec check | Pass |
| SP-O Clang static analysis, `src/render/Viewport.cpp` and the parity workspace test | Pass |
| **SP-P** full CTest suite, `-j2` (128 tests, 127 enabled) | 127 passed (530.3 s) |
| SP-P `parity.history` | Passed (new `historySuppression` checks) |
| SP-P `parity.workspace` native (Cocoa, OpenGL 3.3 core), 11 cases | Passed in two complete runs. The first expectation (unsuppressing Hole XY restores only its source chain) was wrong for the history engine, where Hole XY also follows Hole Y on the body; the test now follows the engine's graph. With the application and engine changes stashed the new case fails (red check). `parity-history-delete.png` inspected. |
| SP-P `module5.*` and `parity.*` CTests | 10 of 10 passed |
| SP-P pinned clang-format, architecture check, spec check | Pass |
| SP-P Clang static analysis, 4 changed translation units | Pass |
| **SP-Q** full CTest suite, `-j2` (129 tests, 128 enabled) | 128 passed (573.7 s), including the new `parity.support_suppression` |
| SP-Q `parity.workspace` native (Cocoa, OpenGL 3.3 core), 14 cases | Passed in two complete runs. `parity-sketch-suppressed.png` inspected. |
| SP-Q red checks | Without the worker skip, `parity.support_suppression` fails on the datum geometry check. Without the FeatureManager flag, it and `suppressSketches` fail. |
| SP-Q pinned clang-format, architecture check, spec check | Pass |
| SP-Q Clang static analysis, 9 changed translation units | Pass |
| **SP-R** full CTest suite, `-j2` (130 tests, 129 enabled) | 129 passed (551.8 s), including the new `parity.support_rollback` |
| SP-R `parity.workspace` native (Cocoa, OpenGL 3.3 core), 15 cases | Passed in two complete runs. `parity-rollback-sketches.png` inspected. In an earlier partial native run (four cases) `renameFeatures` failed once at its first `rectangleOnFront` step, before any rollback; it passed when rerun alone twice, three times paired with `rollbackBar`, and in both complete runs. Recorded as an intermittent UI timing failure, not reproduced. |
| SP-R red checks | Without the worker skip, `parity.support_rollback` fails on the datum geometry check; without the tree ordering, on the row order; without the FeatureManager change, `rollbackSketches` finds no Rollback on a sketch. |
| SP-R pinned clang-format, architecture check, spec check | Pass |
| SP-R Clang static analysis, 10 changed translation units | Pass |
| **SP-S** full CTest suite, `-j2` (130 tests, 129 enabled) | First run: 128 passed (540.6 s); `parity.workspace` failed offscreen at the last step of the new case (Edit Sketch dropped while the worker was busy, see the SP-S section). After the `deferredEdit` fix: 129 passed (533.3 s). |
| SP-S `parity.workspace` offscreen (as CTest runs it), 16 cases | Before the fix, the new case failed at the same step in three runs. After it, 16 of 16 passed. |
| SP-S `parity.workspace` native (Cocoa, OpenGL 3.3 core), 16 cases | Passed in two complete runs (78.9 s and 77.4 s). `parity-sketch-rotated.png` inspected: in the Isometric view the rectangle and the circle (drawn as an ellipse) lie on Front Plane, registered with the boss. |
| SP-S red check | With the main-window change stashed (the 3D view does not follow the canvas camera frame), `rotateWhileSketching` fails when it checks that the 3D view rotated with the sketch. |
| SP-S pinned clang-format, architecture check, spec check | Pass |
| SP-S Clang static analysis, 7 changed translation units | Pass |
