# CM2-D — the two CM2-C app bugs and the open CM2 course cases: verification

12 December 2026. Branch `review/cm2-d-fixes-open-cases-20261212`, from `main` at `394e6b2`
(after pull request #21 merged).
Decision: [core-modeling-cm2-d-open-cases.md](../decisions/core-modeling-cm2-d-open-cases.md).
Artifacts: [cm2-d-fixes-open-cases-20261212](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/)
(local paths replaced by `<repo>` and `<scratch>`).

Everything below ran on the available Mac (Apple silicon, macOS 27.2, Qt 6.10.0, debug
build `build/macos-debug`). Windows, Linux, device and 8 GB resource checks were **not
run**. Those gates stay Blocked, and so do the deferred gates 6.1b/6.4c/7.4c.

## The two app bugs

Each bug was reproduced first by a failing native test, before any production change
([red-before-fixes.txt](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/red-before-fixes.txt)):

| Bug | Red test | Cause | Fix |
| --- | --- | --- | --- |
| After a refused extend, with the Trim tool still active, Finish Sketch does nothing until the edit is cancelled | `OpenCasesNative::refusedExtendThenFinish`: "Apply or cancel the line edit preview before finishing" | The worker refused the preview, but the panel kept the request's before-state, so the panel thought a preview was pending | `SketchPanel.cpp`: when a line edit request fails with no candidate, the before-state is cleared and Apply disabled. The refusal message stays shown |
| The R25 circle's label briefly reads "Radius 0 mm" | `OpenCasesNative::radiusLabelBeforeSolve`: the label read "Radius 0 mm" | A dimension relation added in the PropertyManager carried only its expression; its value stayed 0 until the worker solved the draft | `SketchPanel.cpp`: `addRelation` evaluates the expression with the draft's names and stores the value when its kind (length or angle) fits. An expression that does not evaluate is still left for the worker to refuse |

## The open CM2 cases

CM2-C left 11 cases open: 2 partial, 1 store only and 8 not covered. Ten now pass in store
tests (`cm2.open_cases`) and native tests (`cm2.open_cases_native`). Nothing in the native
tests is seeded: geometry is drawn with canvas clicks with Grid snap on, picked on the canvas
and edited through the Sketch PropertyManager. Every operation is previewed by the worker,
applied, undone and redone, and every store candidate is solved and round-trips through the
schema 5 store format.

| Row | Case | Before | Now | Store test | Native test |
| --- | --- | --- | --- | --- | --- |
| CM-041 Power trim | A circle or an arc part (T3 p. 11) | Partial | Pass | `editing.cpp` (CM2-C) | `powerTrimCircle`: Power trim mode on a circle crossed by a line; the clicked part goes and the rest stays one arc |
| CM-041 | A drag trace across entities | Not covered | Pass | `powerTrimTrace` | `powerTrimTrace`: a gray trace across three lines trims each where it crosses |
| CM-041 | Extend or shorten by click and move | Not covered | Pass | `powerTrimMove` | `powerTrimMove`: a click on a line end, a move and a click extends the line along itself; again shortens it |
| CM-042 Corner | A line and an arc, and two arcs | Store only | Pass | `editing.cpp` (CM2-C) | `cornerArcs` |
| CM-045 Trim to closest | Drag to extend to an entity (T3 pp. 12–13) | Not covered | Pass | `dragExtend` | `dragToExtend` |
| CM-046 Dynamic extend | A chosen boundary out of reach: the apparent intersection (T3 pp. 11–12) | Partial | Pass | `dynamicExtendApparent` | `extendApparent` |
| CM-054 Chamfer | Two lines that do not intersect (T3 p. 26) | Not covered | Pass | `chamferApart` | `chamferApart` |
| CM-065 Offset Entities | A face or edge picked in Offset Entities (T3 p. 32) | Not covered | **Not covered** | — | — |
| CM-067 Circular sketch pattern | Display instance count (T3 p. 15) | Not covered | Pass | `displayInstanceCount` | `displayInstanceCount` |
| CM-075 Dynamic mirror | Mirror while drawing (T3 p. 21, T5 p. 7) | Not covered | Pass | — (a UI behaviour; the mirror itself is the CM2-C Dynamic mirror case) | `mirrorWhileDrawing` |
| CM-075 | A line ending square on the mirror line merges with its mirror | Not covered | Pass | `mirrorMerge` | `mirrorWhileDrawing` (the bottom and top lines of T3 Tutorial 2) |

`OpenCasesNative::saveReopen` saves, closes and reopens every sketch the native tests made
and compares the encodings.

CM-065 is not built. Offset Entities takes sketch curves. A model face or edge is converted
into the sketch first (Convert Entities) and then offset, and that path passes natively
(`EngineGapsNative::offsetConverted`). An offset picked straight from a face would have to
stay associated with the face's edges when the model changes. That needs an Offset support
kind in the support model, which does not exist. The reason is in the register.

Feature-pattern Instances to Skip belongs to CM6 and was not touched.

## Production changes

| File | Change |
| --- | --- |
| `apps/desktop/SketchPanel.cpp`, `SketchPanel.hpp` | Bug fixes 1 and 2. Power trim click and move; the drag trace and Trim to closest drag sent on release; the method list refreshed when the method changes; Display instance count; Dynamic Mirror while drawing (drawn curves mirrored once the worker is idle, applied at once unless a constraint would be removed) |
| `apps/desktop/SketchEditingUI.cpp` | `requestLineEdit` takes an explicit request; Display instance count in both pattern PropertyManagers and Edit Sketch Pattern; Dynamic Mirror with one line selected turns mirroring on and off |
| `src/render/SketchView.cpp`, `SketchView.hpp` | The gray trim trace; the `traced` signal; a pick limited to curves; the "N instances" label; the symmetry marks on the mirror line. Dimension and instance-count label lists for tests. Display only |
| `src/sketch/LineEditing.cpp` | Power trim trace and click and move; Trim to closest drag to extend; Dynamic extend to the apparent intersection; a line square to the mirror line merged with its mirror; `display_count` in pattern layouts |
| `src/sketch/EditHistory.cpp` | A pattern definition accepts the optional boolean `display_count` |
| `tests/core_modeling/open_cases.cpp`, `open_cases_native.cpp`, `CMakeLists.txt` | `cm2.open_cases` and `cm2.open_cases_native` |
| `tests/core_modeling/editing.cpp`, `course_t3_native.cpp` | Expectations changed by decisions 6 and 10: an out-of-reach Dynamic extend with a chosen boundary now reaches the apparent intersection; the Tutorial 2 bottom and top lines are one line each, as in the course |

No wire command, worker command or store schema version changed. The edit request takes new
optional keys, each validated by the worker. Every candidate is still computed by the
worker; the desktop sends picks, traces and options and shows what comes back.

## Results

| Check | Result |
| --- | --- |
| `cm2_open_cases_native`, Cocoa 100, 125, 150, 175 and 200 % | 14 of 14 at every scale (run 3, after the falsification change below; [logs](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/), `cm2_open_cases_native-native-*.txt`). Run 1 failed `radiusLabelBeforeSolve` at 125–200 %: `repaint()` did not paint before the labels were read, so the test now paints the canvas synchronously with `grab()`. Run 2 passed 14 of 14 at every scale |
| `cm2_course_t3_native`, the same five scales | 9 of 9 at every scale |
| `cm2_editing_native`, the same five scales | 10 of 10 at every scale |
| `cm2_engine_gaps_native`, the same five scales | 10 of 10 at every scale ([summary](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/native-summary.txt), [script](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/native-run.sh.txt)) |
| Screenshots | 100 and 200 %, twelve each ([screenshots](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/screenshots/)) |
| Full `ctest --preset macos-debug -j2` | 156 of 156 enabled tests pass in 774 s; `harness.deliberate_failure` is disabled by design ([ctest-full.txt](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/ctest-full.txt)). No test timed out. This ran before the `powerTrimCircle` change below, which touches only that test |
| Production falsification | Ten mutations, each restored from git ([falsification.txt](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/falsification.txt), [script](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/falsify.py.txt)); the production diff after restore is empty. Each fails at least one test. Two left a native case passing: drag to extend always extending the end fails the store case (`dragExtend`) but not `dragToExtend`, whose drag is past the end anyway; and the method list not refreshed on a method change failed nothing, because `powerTrimCircle` run alone starts in Power trim. That test now starts from a line-only method and checks the circle is not offered, and the mutation fails it (run 2). After the restores, `build/macos-debug` was rebuilt and the 58 offscreen `cm1`, `cm2`, `cm5`, `module3` and sketch tests pass ([ctest-after-falsification.txt](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/ctest-after-falsification.txt)); `cm2_open_cases_native` was rerun natively at all five scales (run 3) |
| Clang static analyzer | No findings on eight of the nine changed `.cpp` files. `src/render/SketchView.cpp` reports `cplusplus.NewDeleteLeaks` inside Qt's `invokeMethod`, reached from `SketchView::event` (line 436). That is the same pre-existing report CM1-B, CM1-C and CM1-D recorded; the code there is unchanged since `d2599ab`, and none of this change's edits are on the path ([static-analysis.txt](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/static-analysis.txt)) |
| Checks | `format_sources`, `check_source`, `check_isolation`, `check_architecture`, `check_core_modeling` (with and without `--sources`) and `check_specs` pass ([checks.txt](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/checks.txt)) |
| Not run | Windows, Linux, device and 8 GB resource checks. They stay Blocked, as do 6.1b/6.4c/7.4c |

Observations:

- An earlier copy of the CM2-C run 1 logs (a `trimMethods` pick failure at 200 %, fixed in
  CM2-C) was briefly placed in this folder by mistake. It was removed, and the four native
  tests were run again on this branch (above).
- `CourseT3Native::otherCases` still dismisses its refused extend before Finish Sketch, as
  CM2-C wrote it. `refusedExtendThenFinish` covers finishing without dismissing.

## Register

The helper that updated the register is in the artifacts
([register-cm2d.py.txt](artifacts/core-modeling/cm2-d-fixes-open-cases-20261212/register-cm2d.py.txt)).
Each case's `variant_evidence` names its store and native test and the five scales.

| Outcome | Cases |
| --- | --- |
| Pass on the available Mac | 58 of 59 |
| Not covered | 1: a face picked in Offset Entities (CM-065), with its reason |

34 of the 35 rows pass every case; CM-065 is the exception. Every row stays In progress,
with full acceptance Blocked.

## Task status

- CM2.a and CM2.c stay Pass on the available Mac.
- CM2.e (verify analytical geometry, constraint retention and transactional workflows,
  including documented unsupported offset cases) is marked **Pass on the available Mac**,
  in the sense of CM1-D: every case that exists passes store and native tests, and the
  unsupported offset case is documented.
- CM2.b (the operations) and CM2.d (selection, previews and native controls) stay **In
  progress**: Offset Entities does not take a face picked directly, which needs an Offset
  support kind.
- A new `CM2.d-open-cases` record holds this slice.

## Hosted CI

[PR #22](https://github.com/Velodev-io/DatumForge/pull/22), run
[48962358474](https://github.com/Velodev-io/DatumForge/actions/runs/48962358474) on
`43d8b78`: **success**. Select systems, macOS arm64, Linux x86_64 and Windows x86_64 all
passed. The earlier run 48959994775 on `18bc672` was cancelled when `43d8b78` superseded it.
These are the hosted headless jobs only. They do not stand in for the Windows, Linux, device
or 8 GB checks above, which stay Blocked.
