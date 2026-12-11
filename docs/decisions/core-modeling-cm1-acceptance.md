# CM1-D: closing CM1 leftovers and per-variant acceptance

11 December 2026. The last CM1 queue worker (CM1-D) of the user's "do everything in order"
request. Branch `review/cm1-d-acceptance-20261211` from `main` at bf0d0fb. Preserve
deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB baseline.
Evidence: [verification record](../testing/core-modeling-cm1-d-acceptance.md).

## 1. The intermittent native hang

`cm1.relation_rows_native` `projectedOperands` once stopped at 150 % on Cocoa until
QtTest's 300 s timeout, with no output after the session started. That pattern means a
nested event loop that never returned: a modal dialog whose `test::whenModal` never acted,
or whose `exec()` missed the close.

It did not reproduce: 15 runs of `projectedOperands` alone and 12 of the whole binary at
150 % with the old helper, then 12 more of the whole binary at 150 % with the new one, all
passed in 18–19 s. With `CAD_MODAL_TRACE=1`, every modal of those runs was ready on the
first poll.

`whenModal` (tests/support/modal.hpp) now bounds both stalls, in the test helper only:

- A matching dialog that is visible inside its `exec()` loop but whose window Cocoa never
  reports as exposed is acted on after 2 s, with a warning. The action drives the dialog's
  widgets and needs no exposed window.
- After the action closes the dialog, the enclosing loop is interrupted every 20 ms, for
  up to 5 s, until `exec()` has returned. A nested test wait can consume Cocoa's single
  wake-up; this replaces the single `interrupt()`.

No production cause was found. The worker replies were not involved: the trace showed
no outstanding request at any modal.

## 2. Leftovers from CM1-A to CM1-C

**Explicit repair after a topology change, natively.** Deleting the source hole from the
plate's sketch makes Finish Sketch fail with `ReferenceMissing`. The draft stays open, and
"Repair supports in this sketch draft" opens the Support editor on it. The conversion's
source inspects as `Missing`, another hole's edge is chosen, previewed and applied, and the
drawn ring follows it. This found a defect: the repair button stayed **disabled** after the
refused Finish, because its `Client::changed` handler ran before the one that ends the
commit. It now treats an idle worker in `Failed` as the end of the commit.

**Other upstream edits on a converted sketch** (all from the FeatureManager):

| Edit | Outcome |
| --- | --- |
| Extrude depth 10 → 14 mm, one hole | The reference follows (same topology, one matching edge); one revision |
| The same edit with two alike holes | Refused with `ReferenceMissing`: the other hole's edge matches by structure, so nothing is guessed ([upstream follow](core-modeling-cm5-upstream-follow.md)) |
| Suppress the extrude | The converted sketch is suppressed with it (SP-Q); Unsuppress with Dependents restores both |
| Delete the extrude | Refused with the Rebuild error box (`ReferenceMissing`); the part is unchanged (SP-J keeps no dangling references) |

**Convert Entities while sketching (CM1-B item c).** In sketch editing, a selection click
on the canvas that hits no sketch entity now reaches the 3D view below
(`SketchView::modelClicked`, routed by `MainWindow`). Plain click replaces the picks;
Ctrl/Cmd or Shift adds or removes, as in the viewport. A **Convert Entities** button in the
sketch PropertyManager (not on a toolbar, so the toolbar-fit constraint is unchanged)
opens the Support editor in Convert Entities with the picks as sources and the edited
sketch as target (`SupportEditor::convertInto`). The draft is committed with the
conversion, as Repair supports does, and editing resumes on the same sketch with the
converted members. Undo therefore takes back the draft and the conversion together.

**Faces as conversion sources.** Ctrl/Cmd-click with the Face filter adds a face pick
(shaded in the selection colour). The Support editor maps it to the exact Face reference;
the worker already converts a face's outer edges. A plain click on a face still selects it
for the workspace and makes no Convert pick, so other face workflows are unchanged.

**Silhouette edges** stay open. A silhouette depends on the view direction; it needs its
own reference type and a worker projection, which is more than this change.

**Native Concentric, Coradial and Ellipse tangent on the canvas, and Perpendicular with a
centerline** pass with canvas picks (`cm1.picking_native canvasConicRelations`,
`cm1.relation_rows_native lineRelations`).

## 3. Per-variant acceptance

Every CM1 row of the register now carries the fields the CM5 rows use
(`contract_status`, `implementation_status`, `engine_verification_status`,
`storage_verification_status`, `native_verification_status`, `full_acceptance_status`,
`exact_test_functions`, `native_case`, `expected_result`, `upstream_repair_scenario`,
`prerequisites`) plus `acceptance_outcome`. Each relation row's required operand or option
case has a `variant_evidence` entry: outcome, store test, native test and scales.
`tools/check_core_modeling.py` enforces them for CM1 and the implemented CM5 rows.

Outcomes of the 89 cases: 77 pass on the available Mac (store and native), 3 partial,
5 store only, 1 native only, 3 not covered. The open ones are:

- **Not covered:** Horizontal with the sketch origin (the origin is not a selectable sketch
  entity), Horizontal with a point of another sketch, Concentric of an arc with a converted
  vertex.
- **Partial:** a point pair Horizontal with an external axis (the axis acts as a line);
  Coincident on a trimmed arc beyond its ends; a line of another sketch used without
  converting it.
- **Store only:** Concentric of an arc with a converted circular edge; Tangent of a
  projected edge and an arc; Pierce of a free sketch point; Curve tangent with a 3 Point
  Arc (Spline/Arc, Ellipse/Arc).
  A native trial was refused with "Contact parameter lies outside its selected curve
  range" at the arc's lowest point; this is recorded, not resolved.
- **Native only:** Pierce of a line endpoint (the store test pierces a free point).

The older `cm1_contracts` native workflows (rectangles, slots, curves, point relations,
Pierce) did not run natively in this session: `QTest::qWaitForWindowActive` failed for
them. Their five-scale evidence is the 25 October 2026 run, and the register says so; they
pass offscreen in the current suite.

Full acceptance stays **Blocked** on every row: Windows and Linux native sessions, the
physical 8 GB baseline, input devices and assistive technology, a person at the mouse,
installed builds and deferred gates 6.1b/6.4c/7.4c.

## 4. CM1.a–e status

CM4 and CM5 tasks were marked Pass "on the available Mac" when each task's own scope was
verified there. On that test:

- **CM1.c Pass on the available Mac.** Semantic groups, curve definitions and relations
  persist with compatibility and identity checks, undo/redo, reopen and failure-safe
  commits (cm1.rectangles, cm1.slots, cm1.curves, cm1.relations, cm1.pierce, the CM1
  conversion stores, and each native case's save and reopen).
- **CM1.a, CM1.b, CM1.d, CM1.e stay In progress.** CM1.a lacks a reference contract for the
  sketch origin and for another sketch's point or line used without conversion. CM1.b and
  CM1.d have the open operand cases above. CM1.e says the milestone stays open until all
  variants pass, and 12 of the 89 cases do not.
