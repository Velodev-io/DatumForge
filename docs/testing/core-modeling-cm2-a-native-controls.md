# CM2-A — Native controls for the sketch editing operations: verification

11 December 2026. Branch `review/cm2-a-native-controls-20261211`, from `main` at `fd6fa3a`.
Decision: [core-modeling-cm2-native-controls.md](../decisions/core-modeling-cm2-native-controls.md).
Artifacts: [cm2-a-native-controls-20261211](artifacts/core-modeling/cm2-a-native-controls-20261211/).

Everything below ran on the available Mac (Apple silicon, macOS 27.2, Qt 6.10.0, debug
build `build/macos-debug`). Windows, Linux, device and 8 GB resource checks were **not
run**. Those gates stay Blocked, and so do the deferred gates 6.1b/6.4c/7.4c.

## What changed

| File | Change |
| --- | --- |
| `apps/desktop/SketchPanel.hpp`, `SketchPanel.cpp` | Operation rows (second pick, mirror line, chamfer type, cap ends, numeric options, check boxes) in the sketch-edit PropertyManager; Corner's two canvas picks; the selection feeds the open operation |
| `apps/desktop/SketchEditingUI.cpp` | `beginEditOperation`, `editOperationModes`, `takeEditSelection`, `layoutSketchEdit` and `sketchEditRequest`: methods per family, rows per method, the worker request in SI units |
| `apps/desktop/WorkspaceChrome.cpp` | Eleven `sketch.op.*` commands with short tab labels; Fillet, Mirror, Pattern and Move flyouts after Smart Dimension; duplicate Ordinate and Path Length tab buttons removed (they stay in the Smart Dimension flyout and Tools > Dimensions) |
| `apps/desktop/MenuBar.cpp` | Tools > Sketch Tools lists every operation |
| `tests/core_modeling/editing_native.cpp`, `CMakeLists.txt` | `cm2.editing_native` |

There are no worker, wire or storage changes.

## Native test: `cm2.editing_native`

Nothing is seeded. Each case draws its sketch with canvas clicks, with Grid snap on so
points land on whole millimetres. Geometry is selected with a plain click on empty space
and Ctrl/Cmd-clicks, in click order. Each operation is started from its Sketch tab button
or flyout, or from Tools > Sketch Tools if the tab has overflowed. The case sets the
PropertyManager options, previews through the worker, accepts any constraint disclosure
and applies. It then undoes and redoes through the CommandManager, finishes the sketch and
compares the result exactly with the expected geometry.

| Case | Covers |
| --- | --- |
| `controls` | All eleven commands disabled outside a sketch; the PropertyManager title, method and shown/hidden rows for eight commands; Bidirectional reveals Cap ends; clearing Equal spacing reveals Angle between instances; Mirror's Copy default; a preview in flight is discarded when an option changes (never delivered, nothing to apply, draft unchanged); Cancel closes the operation |
| `filletAndChamfer` | Sketch Fillet on a corner point (R5, exact radius and trimmed lines); Sketch Chamfer by Unequal distance (6/4), Equal distance (5) and Angle distance (6 at 45°), each an exact chamfer line |
| `offsetChain` | Three-line chain, bidirectional with arc caps (R4); single line with Make base construction; the same reversed (opposite side); bidirectional with line caps. All 17 lines and 2 arcs checked exactly |
| `mirror` | Mirror Entities about a picked centerline (Symmetric added); Dynamic Mirror about the same line |
| `patterns` | Linear 3 × 2 at 10/12 mm (six circles); Circular, 4 over 360° about (50, 0), exact lines |
| `transforms` | Move 5 mm; Copy 10 mm; Rotate 90° about the origin; Scale ×2 keeping the original; exact lines |
| `powerTrimAndCorner` | Power trim with the source picked on the canvas and the removed part clicked; Corner with both lines picked on the canvas and two keep-side clicks |
| `saveReopen` | The six finished sketches save and reopen with identical encodings |

## Results

| Check | Result |
| --- | --- |
| `cm2.editing_native` offscreen (ctest) | 10 of 10 pass |
| `cm2.editing_native` Cocoa 100, 125, 150, 175 and 200 % ([script](artifacts/core-modeling/cm2-a-native-controls-20261211/native-run.sh.txt), [summary](artifacts/core-modeling/cm2-a-native-controls-20261211/native-summary.txt)) | 10 of 10 pass at each scale, exit 0; the expected device pixel ratio is checked at start. Screenshots at 100 and 200 % in [screenshots](artifacts/core-modeling/cm2-a-native-controls-20261211/screenshots/) |
| Affected suites before the full run (`module3`, `module4`, `cm1`, `cm2`, `cm5`, `parity`, `completion`) | 68 of 68 pass; `module4.workspace` still finds Smart Dimension on the Sketch tab at 1280 × 800 |
| Full `ctest --preset macos-debug -j2` | 151 of 151 enabled tests pass in 748 s; `harness.deliberate_failure` is disabled by design ([log](artifacts/core-modeling/cm2-a-native-controls-20261211/ctest-full.txt)) |
| Falsification ([log](artifacts/core-modeling/cm2-a-native-controls-20261211/falsification.txt)) | Four production mutations, each restored afterwards: canvas selection not taken (5 cases fail); angles sent unconverted (3 fail); cap ends never sent (1 fails); Corner's first-pick state never set (1 fails) |
| Clang static analyzer on the five changed `.cpp` files ([log](artifacts/core-modeling/cm2-a-native-controls-20261211/static-analysis.txt)) | No findings |
| `tools/format_sources.py` (pinned clang-format 21.1.8), `check_source.py`, `check_isolation.py` | Pass |
| `tools/check_architecture.py build/macos-debug` | Pass: UI has no exact-kernel/database/test dependency; the worker owns OCCT |
| `tools/check_core_modeling.py` | Pass: 272 rows, deferred gates preserved |

A first version of the construction code crashed every widget test. Checking "Equal
spacing" fired its handler before the disclosure list existed. The default is now set
before the handler is connected. During the offscreen runs the Preview button was briefly
zero-height until the PropertyManager laid out its new rows. The test waits for the layout,
as a user's next click would.

## Hosted CI

Pull request #19, run 48833273850 on 758d8ad: **success** on the first attempt.

| Job | Result |
| --- | --- |
| Select systems | Pass |
| Linux x86_64 (headless) | Pass, 20 min |
| Windows x86_64 (headless) | Pass, 30 min |
| macOS arm64 | Pass, 32 min |

Hosted CI runs headless. It does not stand in for the Windows or Linux native sessions,
which were not run.

## Register

The 30 CM2 rows CM-041, CM-042 and CM-048 to CM-075 now record `native_verification_status`.
Where covered, they also record `native_case` and this record's evidence. No row's status
changes; every row stays In progress. Native coverage:

- **Pass natively at five scales:** CM-041, 042, 049, 050, 054–056, 058–064, 066–068 and
  070–075.
- **Partial:** CM-069. Centre, count and spacing are set at creation; an applied pattern
  cannot be reopened for editing.
- **Not covered natively:** CM-048 (shared radius), CM-051 (arc/arc), CM-052 (line/arc),
  CM-053 (spline fillets), CM-057 (constraint-loss disclosure: no CM2-A case produced
  one; the path is shared with Trim / extend) and CM-065 (projected edges/faces).
- CM-043 to CM-047 (the October straight-line slice) are unchanged.

## Left for CM2-B

- Course-corpus replay of the T3 editing exercises and per-variant acceptance for every
  CM2 row, in the CM1-D style (`variant_evidence`, `acceptance_outcome`, checker rules).
- Native cases for the rows above that are not covered: shared-radius, arc/arc, line/arc
  and spline fillets; a chamfer or trim that discloses a controlling dimension; offsets
  of projected edges and faces.
- Instances to Skip for both patterns, and reopening an applied pattern to edit it. Both
  need engine work first.
- Dedicated icons for the eleven new commands. They use the registry's generic sketch
  icon.
- Windows, Linux, device and resource (8 GB) runs.
