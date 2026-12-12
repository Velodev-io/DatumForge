# CM2-C — T3 course corpus and per-variant acceptance: verification

12 December 2026. Branch `review/cm2-c-course-acceptance-20261212`, from `main` at `dc571d9`.
Decision: [core-modeling-cm2-course-acceptance.md](../decisions/core-modeling-cm2-course-acceptance.md).
Artifacts: [cm2-c-course-acceptance-20261212](artifacts/core-modeling/cm2-c-course-acceptance-20261212/)
(local paths replaced by `<repo>`, `<scratch>`, `<temp>` and `<home>`).

Everything below ran on the available Mac (Apple silicon, macOS 27.2, Qt 6.10.0, debug
build `build/macos-debug`). Windows, Linux, device and 8 GB resource checks were **not
run**. Those gates stay Blocked, and so do the deferred gates 6.1b/6.4c/7.4c.

## Sources

The T3 "Editing Part" PDF was read from the restored course folder. Its page text was taken
from the repository cache (`docs/research/course-source-cache/T3 EDITING PART.txt`), and the
pages with figures were rendered with PDFKit and read: Figures 3-8, 3-9, 3-11, 3-12, 3-19,
3-20, 3-22, 3-23, 3-25 and 3-30. Every oracle value is a course value:

- **Tutorial 1** (pp. 2–17): R40 and R10 circles 60 apart; lines from the R10 quadrants;
  six lobes; six R5 circles; an R25 circle.
- **Tutorial 2** (pp. 17–28): the line chain 75, 30, 50, 70 from the origin, mirrored; R10
  circles at (±55, 15); R10 fillets at the four corners of Figure 3-19; 10 mm chamfers at
  the two corners of Figure 3-22.
- **Tutorial 3** (pp. 28–34): the chain 15, 20, 20, 20, 70, 20, 20, 20, 15, offset 2.5 to
  both sides. Figure 3-25's reference dimensions (17.5, 15, 75, 140 and 5) agree with the
  oracle.

The course's Exercises 1–4 (pp. 37–40) have no steps. Their dimensions are in figures only,
and they were not built.

## Course oracle and native test: `cm2.course_t3_native`

Nothing is seeded. Every sketch is drawn with canvas clicks with Grid snap on. Geometry is
selected on the canvas (a plain click on empty space clears, Ctrl/Cmd-click adds), and
commands start from the Sketch tab, its flyouts or Tools > Sketch Tools. Every operation is
previewed by the worker, applied, undone and redone.

| Case | Covers | Exact check |
| --- | --- | --- |
| `tutorial1` | R40 and R10 circles; two lines; Trim to closest on both line stubs, the R40 circle (Figure 3-8) and the R10 circle; Circular Sketch Pattern of both lines and the arc, 6, equal spacing; Trim to closest on the R40 arc at the other five lobes (step 27); an R5 circle at the lobe centre patterned 6 times; an R25 circle | 12 lines, 6 lobe arcs (R10, 180°), 6 R40 arcs of 60° − 2·asin(1/4), 7 circles, all within 1e-7 mm; the extruded volume matches 10 mm × the oracle area (5984.77 mm²) within 1e-9 relative |
| `tutorial2` | Centerline; left half of the section and its R10 circle; Dynamic Mirror of all six about the centerline; Sketch Fillet R10 at the four corners (three Equal relations); Equal distance chamfers of 10 at both top corners; the first chamfer lists the Symmetric relation it removes and needs consent, and the second lists none | The lines, arcs and circles of Figure 3-23 within 1e-7 mm; the bottom and top lines each as two lines that meet on the centerline; volume = 10 × (7900 − 200π) mm³ |
| `tutorial3` | The nine-line chain; Offset Entities with Select chain (on by default, one line picked), 2.5 mm, Bi-directional, Cap ends Line, Base geometry construction | 20 offset lines with mitred corners and 2 caps, 9 construction lines, all within 1e-7 mm; volume = 10 × 1100 mm³ |
| `trimMethods` | Trim away inside and Trim away outside (two boundaries picked in the list); Trim to closest on a line; Dynamic extend to a boundary; Extend to apparent intersection with a boundary short of the line's path | Each result line within 1e-9 mm |
| `splineFillets` | Two splines meeting in a V, and a spline with a 3 point arc, each filleted R2 on the shared corner point | Two R2 arcs, two Fillet records; each arc end is the end of a neighbour, where the neighbour's direction is perpendicular to the radius (cosine below 1e-5) |
| `otherCases` | Corner on crossing lines (the kept parts clicked); Offset Entities on a circle; Dynamic extend with nothing beyond the clicked end | The corner lines exact; the R5 circle and its R8 offset; the extension refused with `ReferenceMissing`, Apply disabled and the draft unchanged |
| `saveReopen` | Every sketch saved, closed and reopened | Identical encodings |

## Production changes

| File | Change |
| --- | --- |
| `src/sketch/LineEditing.cpp` | Trim to closest on a circle or an arc goes through the Power trim removal and keeps its own method in the record; a trimmed circle keeps the rest as one arc and an arc keeps at most two; Mirror and Dynamic Mirror drop the mirror line from the entities, share ends on it, skip a line along it and add one Symmetric relation per mirrored point |
| `apps/desktop/SketchEditingUI.cpp`, `SketchPanel.cpp` | Trim to closest lists circles and arcs as sources; the Select chain check box (on by default) sends `chain: true` when one entity is picked |
| `tests/core_modeling/editing.cpp` | Trim to closest on the course's tangent lobe and on a line; the quadrant trim now keeps one 270° arc; the Tutorial 2 mirror (shared ends, one Symmetric per point, the mirror line not copied, a mirror of only the mirror line refused) |
| `tests/core_modeling/editing_native.cpp`, `engine_gaps_native.cpp` | Select chain is shown for Offset Entities; the single converted edge clears Select chain |
| `tests/core_modeling/CourseT3.hpp`, `course_t3_native.cpp`, `CMakeLists.txt` | The oracle and `cm2.course_t3_native` |

There are no worker, wire or store format changes. The UI holds no exact geometry:
candidates come from the worker and are displayed as received. The Sketch tab is unchanged,
so the `module4.workspace` toolbar fit at 1280×800 is unaffected. That test is part of the
full run.

## Results

| Check | Result |
| --- | --- |
| `cm2_course_t3_native`, Cocoa 100, 125, 150, 175 and 200 % | 9 of 9 at every scale (run 3, after the falsification change below; [logs](artifacts/core-modeling/cm2-c-course-acceptance-20261212/), `cm2_course_t3_native-native-*.txt`). Run 1 failed `trimMethods` at 200 % only: a Ctrl-click near a line end picked the end point. The picks moved to the middle of longer lines ([run 1 at 200 %](artifacts/core-modeling/cm2-c-course-acceptance-20261212/cm2_course_t3_native-native-200-run1.txt)); run 2 passed 9 of 9 at every scale |
| `cm2_editing_native`, the same five scales | 10 of 10 at every scale |
| `cm2_engine_gaps_native`, the same five scales | 10 of 10 at every scale |
| Screenshots | 100 and 200 %, ten each ([screenshots](artifacts/core-modeling/cm2-c-course-acceptance-20261212/screenshots/)) |
| Full `ctest --preset macos-debug -j2` | 154 of 154 enabled tests pass in 784 s; `harness.deliberate_failure` is disabled by design ([ctest-full.txt](artifacts/core-modeling/cm2-c-course-acceptance-20261212/ctest-full.txt)). No test timed out |
| Production falsification | Six mutations, each restored from git ([falsification.txt](artifacts/core-modeling/cm2-c-course-acceptance-20261212/falsification.txt)). Five failed a test. The sixth, making arcs of the same circle boundaries again, failed none: arcs of one circle that only meet at their ends cut nothing. That skip was removed from production instead of kept untested. After the removal, the 62 `cm1`, `cm2`, `cm3`, `cm5`, `module3` and sketch tests pass offscreen ([ctest-after-skip-removal.txt](artifacts/core-modeling/cm2-c-course-acceptance-20261212/ctest-after-skip-removal.txt)), and `cm2_course_t3_native` was rerun natively at all five scales (run 3) |
| Checker falsification | Six register mutations (variant evidence removed, full acceptance not `Blocked:`, a Pass case without native evidence, a row claiming every variant passes, required cases removed, a test function that does not exist); each fails `check_core_modeling.py`, and the register was restored unchanged ([checker-falsification.txt](artifacts/core-modeling/cm2-c-course-acceptance-20261212/checker-falsification.txt)) |
| Clang static analyzer | No findings on the seven changed `.cpp` files ([static-analysis.txt](artifacts/core-modeling/cm2-c-course-acceptance-20261212/static-analysis.txt)) |
| Checks | `format_sources`, `check_source`, `check_isolation`, `check_architecture`, `check_core_modeling` (with `--sources`) and `check_specs` pass ([checks.txt](artifacts/core-modeling/cm2-c-course-acceptance-20261212/checks.txt)) |
| Not run | Windows, Linux, device and 8 GB resource checks. They stay Blocked, as do 6.1b/6.4c/7.4c |

Observations, not fixed:

- With the Trim tool still active after a refused Dynamic extend preview, Finish Sketch did
  not finish, and the refusal message stayed. After Cancel and the Select tool, it
  finished. The test dismisses the refused edit first.
- In the screenshot taken right after the R25 circle's Radius relation was added, its label
  reads "Radius 0 mm". The finished sketch holds 25 mm exactly.

## Register

Every CM2 row (CM-041 to CM-075) now has:

- `required_option_cases` (CM-053 keeps its `required_operand_cases`) and a
  `variant_evidence` entry per case;
- the layer statuses, `exact_test_functions`, `native_case`, `expected_result`,
  `upstream_repair_scenario`, `prerequisites` and `acceptance_outcome`;
- a full acceptance that starts with `Blocked:`.

`tools/check_core_modeling.py` enforces these for CM2 as it does for CM1. The helper that
wrote them is in the artifacts
([register-acceptance.py.txt](artifacts/core-modeling/cm2-c-course-acceptance-20261212/register-acceptance.py.txt)).

| Outcome | Cases |
| --- | --- |
| Pass on the available Mac | 48 |
| Partial | 2: Power trim on a circle or arc (engine, and natively only through Trim to closest); Dynamic extend out of reach (refused with a message; no fallback to the apparent intersection) |
| Store only | 1: Corner on a line and an arc, or two arcs |
| Not covered | 8: the Power trim drag trace; Power trim's click-and-move extend; Trim to closest's drag to extend; a chamfer of lines that do not intersect; a face picked in Offset Entities; Display instance count; Dynamic Mirror while drawing; merging a line with its mirror |

27 of the 35 rows pass every case. The other 8 are CM-041, CM-042, CM-045, CM-046, CM-054,
CM-065, CM-067 and CM-075. Every row stays In progress, with full acceptance Blocked. CM-053
(spline fillet combinations) now passes all three cases natively.

## Task status

CM2.a and CM2.c are marked Pass on the available Mac, in the sense of CM1-D. CM2.b, CM2.d
and CM2.e stay In progress (see the decision). A new `CM2.c-acceptance` record holds this
slice.

## Hosted CI

[PR #21](https://github.com/Velodev-io/DatumForge/pull/21), run
[48953214816](https://github.com/Velodev-io/DatumForge/actions/runs/48953214816) on
`02da9de`: **success**. Select systems, macOS arm64, Linux x86_64 and Windows x86_64 all
passed. These are the hosted headless jobs only. They do not stand in for the Windows,
Linux, device or 8 GB checks above, which stay Blocked.
