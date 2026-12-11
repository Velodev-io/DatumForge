# CM1-D verification: CM1 leftovers and per-variant acceptance

11 December 2026, branch `review/cm1-d-acceptance-20261211` from `main` at bf0d0fb, the
available Mac (macOS 27.2, Apple silicon, Qt 6.10.0, OCCT 7.9), `build/macos-debug`.
Decision: [core-modeling-cm1-acceptance.md](../decisions/core-modeling-cm1-acceptance.md).
Artifacts: [cm1-d-acceptance-20261211/](artifacts/core-modeling/cm1-d-acceptance-20261211/),
paths shown as `<repo>` and `<scratch>`.

Status: production implementation and test helpers verified on the available Mac.
Full acceptance stays **Blocked**: Windows and Linux native sessions, the physical 8 GB
baseline, input devices and assistive technology, a person at the mouse, installed builds
and deferred gates 6.1b/6.4c/7.4c. Nothing here claims those.

## What changed

Production:

- `apps/desktop/SketchPanel.cpp/.hpp`: Repair supports in this sketch draft is enabled after
  a refused Finish Sketch (a defect found by the native repair test); Convert Entities in
  the sketch PropertyManager, which converts the model picks into the edited sketch and
  resumes editing.
- `apps/desktop/SupportEditor.cpp/.hpp`: face picks map to exact Face references;
  `convertInto` targets an existing sketch.
- `apps/desktop/MainWindow.cpp`: routes canvas clicks that hit no sketch entity to the 3D
  view's pick; wires Convert Entities.
- `src/render/SketchView.cpp/.hpp`: `modelClicked` signal.
- `src/render/Viewport.cpp/.hpp`: Ctrl/Cmd-click toggles face picks; picked faces are
  shaded; face picks survive a mesh update while the face is displayed.

Tests: `tests/support/modal.hpp` (bounded modal stalls), new
`tests/core_modeling/upstream_native.cpp` (`cm1.upstream_native`),
`picking_native.cpp` (face pick, `sketchModeConversion`, `canvasConicRelations`),
`relation_rows_native.cpp` (Perpendicular with a centerline, three points Vertical,
`operandMatrix`). Register and checker: `docs/research/core-modeling-coverage.json`,
`tools/check_core_modeling.py`.

## 1. The intermittent hang

| Run | Scale | Result | Artifacts |
| --- | --- | --- | --- |
| `projectedOperands` alone, `CAD_MODAL_TRACE=1` | 150 % | 15 of 15 pass, about 10 s each | [projected-operands/](artifacts/core-modeling/cm1-d-acceptance-20261211/hang-investigation/projected-operands/) |
| Whole `cm1_relation_rows_native`, traced, during the investigation | 150 % | 12 of 12 pass, 18–19 s each | [whole-binary/](artifacts/core-modeling/cm1-d-acceptance-20261211/hang-investigation/whole-binary/) |
| Whole `cm1_relation_rows_native` with the bounded helper, traced, 12 consecutive runs | 150 % | 12 of 12 pass (7 functions each), 18–19 s each | [native/loop150/](artifacts/core-modeling/cm1-d-acceptance-20261211/native/loop150/) |

Not reproduced. The 12 consecutive runs traced 60 modal actions (Support editor and Display
Relations), each entered and returned (60 of 60), with no "not exposed" warning. The
loop binary predates `operandMatrix`; the current binary (8 functions) passed at all five
scales in run 2 below. The fix bounds the two stalls that match the
original log (a nested loop that never returned) in the test helper; see the decision.

## 2. Native runs at five Cocoa scales

`CAD_NATIVE_TEST=1`, `CAD_EXPECTED_DPR`, `QT_SCALE_FACTOR` .5/.625/.75/.875/unset,
`QT_QPA_PLATFORM` unset. Synthetic Qt input (QTest mouse events) on real Cocoa windows.

Run 1 (after the production change, before `operandMatrix` was added):

| Test binary | 100 % | 125 % | 150 % | 175 % | 200 % |
| --- | --- | --- | --- | --- | --- |
| `cm1_picking_native` (4 functions incl. face pick, `sketchModeConversion`, `canvasConicRelations`) | Pass | Pass | Pass | Pass | Pass |
| `cm1_relation_rows_native` | Pass | Pass | Pass | Pass | Pass |
| `cm1_upstream_native` (`topologyRepair`, `featureEdits`) | Pass | Pass | Pass | Pass | Pass |

Run 2 (current binaries):

| Test binary | 100 % | 125 % | 150 % | 175 % | 200 % |
| --- | --- | --- | --- | --- | --- |
| `cm1_relation_rows_native` (8 functions incl. `operandMatrix`) | Pass | Pass | Pass | Pass | Pass |
| `cm1_model_edge_native` | Pass | Pass | Pass | Pass | Pass |
| `cm1_analytic_native` | Pass | Pass | Pass | Pass | Pass |
| `cm1_conic_native` | Pass | Pass | Pass | Pass | Pass |
| `cm1_spline_native` | Pass | Pass | Pass | Pass | Pass |
| `cm5_drawn_courses` | Pass | Pass | Pass | Pass | Pass |
| `cm1_contracts` native functions (6) | Fail: window not active | same | same | same | same |

Logs: [native/run1/](artifacts/core-modeling/cm1-d-acceptance-20261211/native/run1/),
[native/run2/](artifacts/core-modeling/cm1-d-acceptance-20261211/native/run2/); scripts
[native-run.sh.txt](artifacts/core-modeling/cm1-d-acceptance-20261211/native-run.sh.txt),
[native-run2.sh.txt](artifacts/core-modeling/cm1-d-acceptance-20261211/native-run2.sh.txt).

The `cm1_contracts` native functions (`nativeRelations`, `nativeRectangles`,
`nativeSlotTools`, `nativeCurveTools`, `nativePointerPrimitives`, `nativePierceTools`)
failed at every scale at `QTest::qWaitForWindowActive`: their windows could not be made
the active window in this session. That is a session limitation, not a product result;
their five-scale evidence remains the 25 October 2026 run, and the register cites it as
such. They pass offscreen in the full suite.

## 3. Leftovers

| Item | Outcome | Evidence |
| --- | --- | --- |
| Explicit repair after a topology change, natively | Pass; found and fixed the disabled repair button | `UpstreamNative::topologyRepair` |
| Depth change, one hole | Follows, one revision | `UpstreamNative::featureEdits` |
| Depth change, two alike holes | Refused, `ReferenceMissing` (documented: nothing guessed) | `topologyRepair` |
| Suppress the source extrude | Converted sketch suppressed with it; Unsuppress with Dependents restores | `featureEdits` |
| Delete the source extrude | Refused with the Rebuild error box, part unchanged | `featureEdits` |
| Convert a model edge picked while sketching | Implemented: overlay pass-through and PropertyManager Convert Entities | `PickingNative::sketchModeConversion` |
| Faces as conversion sources | Implemented: the face's outer edges | `PickingNative::viewportConversion` |
| Silhouette edges | Open (view-dependent reference type needed) | — |
| Concentric, Coradial, Ellipse tangent on the canvas | Pass | `PickingNative::canvasConicRelations` |
| Perpendicular with a centerline | Pass | `RelationRowsNative::lineRelations` |

## 4. Per-variant acceptance

All 43 CM1 rows carry the outcome fields; the 26 relation and option rows list each of
their 89 cases with store test, native test and scales
([register script](artifacts/core-modeling/cm1-d-acceptance-20261211/register-acceptance.py.txt)).

| Outcome | Cases |
| --- | --- |
| Pass on the available Mac (store and native) | 77 |
| Partial | 3 |
| Store only | 5 |
| Native only | 1 |
| Not covered | 3 |

By row: 18 relation rows pass every case on the Mac (CM-018, 019, 021, 023, 024, 025,
026, 027, 030, 031, 032, 035, 036, 037, 259, 260, 261, 262); 8 stay open (CM-017, 020,
022, 028, 029, 033, 034, 258); the 17 primitive rows (CM-001 to 016, CM-263) record their
creation workflow's outcome. No row is fully accepted. CM1.c is marked Pass on the
available Mac; CM1.a, b, d and e stay In progress (decision §4).

`tools/check_core_modeling.py` falsification, each mutation of the register restored:
a CM1 row with `full_acceptance_status` "Pass: …", a dropped `variant_evidence` case and a
nonexistent test function each failed the check.

## 5. Suite, analysis and checks

| Check | Result |
| --- | --- |
| `ctest --preset macos-debug -j2` (offscreen) | 150 of 150 enabled tests pass, including the new `cm1.upstream_native`; `harness.deliberate_failure` disabled by design; 760 s ([ctest.txt](artifacts/core-modeling/cm1-d-acceptance-20261211/ctest.txt)) |
| Clang static analyzer on the 8 changed `.cpp` files | 7 clean; `src/render/SketchView.cpp` reports `cplusplus.NewDeleteLeaks` inside Qt's `invokeMethod` from `SketchView::event` (line 436), code unchanged since 5f0e749 (SP-B): pre-existing, not from this change, whose only edit there is the `modelClicked` emits ([static-analysis.txt](artifacts/core-modeling/cm1-d-acceptance-20261211/static-analysis.txt)) |
| `tools/format_sources.py` | Pass (373 sources, pinned clang-format 21.1.8) |
| `tools/check_core_modeling.py` | Pass (272 requirements; per-variant fields on every CM1 row) |
| `tools/check_isolation.py` | Pass (97 research files unchanged) |
| `tools/check_source.py` | Pass |
| `tools/check_architecture.py build/macos-debug` | Pass (UI has no exact-kernel, database or test dependency; worker owns OCCT) |
| `docs/scripts/check_specs.py` | Pass, no errors |

Outputs: [checks/](artifacts/core-modeling/cm1-d-acceptance-20261211/checks/). The Convert
Entities button sits in the sketch PropertyManager, not the toolbar, so the
`module4.workspace` toolbar-fit check is unaffected; it passes in the suite above.

## 6. Falsification

Each mutation was applied to the source, the test rebuilt and run, and the source restored
with `git checkout`; then the whole build was rebuilt (exit 0). Script:
[falsify.sh.txt](artifacts/core-modeling/cm1-d-acceptance-20261211/falsify.sh.txt), logs:
[falsify/](artifacts/core-modeling/cm1-d-acceptance-20261211/falsify/).

| Mutation | Test | Result |
| --- | --- | --- |
| Repair button enabled only when not committing (old rule) | `UpstreamNative::topologyRepair`, offscreen | Fails |
| Face picks dropped from Support editor sources | `PickingNative::viewportConversion`, Cocoa 150 % | Fails |
| Canvas no longer forwards empty clicks to the 3D pick | `PickingNative::sketchModeConversion`, Cocoa 150 % | Fails |
| Editing not resumed after Convert Entities | `PickingNative::sketchModeConversion`, Cocoa 150 % | Fails |

After the run, `git status` listed only the uncommitted documentation files; no source
file stayed changed.

## Hosted CI

Pull request #18, run 48805641354 on 7691f7f: **success** on attempt 3.

| Job | Result |
| --- | --- |
| Select systems | Pass |
| Linux x86_64 (headless) | Pass, 21 min |
| Windows x86_64 (headless) | Pass, 44 min |
| macOS arm64 | Pass on attempt 3, 33 min |

Attempts 1 and 2 of the macOS job never ran a step. GitHub reported "The job was not
acquired by Runner of type hosted even after multiple attempts" (hosted macOS arm64
capacity). Only that job was rerun. Hosted CI is headless; it does not stand in for the
Windows or Linux native sessions listed below.

## Not run

Windows and Linux desktop sessions, the physical 8 GB baseline, input devices and
assistive technology, a person at the mouse, installed builds. The `cm1_contracts` native
functions were not rerun natively (section 2).
