# SolidWorks parity program (SP-A to SP-F) — evidence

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

## Verification run (4 December 2026)

| Check | Result |
|---|---|
| Full CTest suite (124 enabled, incl. `module11.benchmarks`) | 123 passed; `cm3.completion` failed |
| `cm3.completion` | Pre-existing intermittent failure in `fullyDefineGroups(Slot)`: it also failed on the untouched baseline, and passed 4 of 5 isolated reruns. Not touched by this work. |
| `parity.workspace` native (Cocoa, OpenGL 3.3 core) | Passed; screenshot inspected |
| Pinned clang-format 21.1.8 | Pass |
| Clang static analysis, 11 changed translation units | Pass, no warnings |
