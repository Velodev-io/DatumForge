# CM5.e.2 — Native replay of the course workflows (seeded sketches)

Date: 6 December 2026. Branch: `review/cm5-e2-native-course-20261206`, stacked on
`02e6389`. Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10,
OCCT 7.9). Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c
and 7.4c remain Blocked and were not run.

## Status

| Layer | Status |
| --- | --- |
| Experiment | None. |
| Production implementation | Done: deterministic Boolean history order, and an order-insensitive provenance comparison on replay (below). |
| Native verification | Pass on the available Mac: the whole `cm5_workflow_contracts` binary (17 slots, including the 5 course replays) at five observed effective Cocoa scales, 100% to 200%, with synthetic Qt input. |
| Full acceptance | Blocked: the end-to-end course claim (the sketches are seeded, see below), CM5.e.5, and the platform, device and resource gates. |

## What is replayed

Five new slots in `WorkflowContractsCM5` (`tests/core_modeling/workflow_contracts_cm5.cpp`)
replay the actual course features through the native user interface. **These are seeded
workflows.**

- **Seeded.** The course sketches are installed with `SetSketches` and
  `SetModelSupports`. They come from the same builders as the engine tests
  (`CourseT5.hpp`, and the new shared `CourseT6.hpp`).
- **Not replayed.** Drawing these course profiles with the native sketch tools. That
  sketch-authoring dependency is recorded separately, and no end-to-end course claim is
  closed with these seeded runs.
- **Native from there.** Each feature is built through:
  - the FeaturePanel fields;
  - the viewport handles;
  - the contour dialog (from/to intervals and reverse traversal);
  - Preview and Accept.

  The slot then checks the saved intents. The exact result comes from a fresh worker
  `MeasurePart` request, not the panel's cached preview. Each slot also undoes and redoes
  the last transaction, then saves, closes and reopens the project. After the reopen, the
  intents must be identical and the measured solid unchanged.

| Slot | Course workflow | Native actions | Exact check |
| --- | --- | --- | --- |
| `courseT5Tutorial1Draft` | T5 Tutorial 1: Direction 1 Blind 10 at 35° inward, Direction 2 Blind 15 | depth and draft handles dragged and restored | volume equal to the kernel-free swept oracle of `cm5.course_t5` (1e-9 relative) |
| `courseT5Tutorial2Revolve` | T5 Tutorial 2: 270° revolve about the construction centreline | axis chosen from the list; angle handle drags 260° to 270° | Pappus on the section (1e-9 relative) |
| `courseT5Tutorial3Thin` | T5 Tutorial 3: Mid Plane 20, thin One-Direction 3 inward | thickness handle drags 2 to 3 mm | loop minus its inward 3 mm offset, × 20 (1e-9 relative) |
| `courseT6Tutorial1ContoursAndReuse` | T6 Tutorial 1, features 1–4 | Mid Plane fields, Add operation, contour dialog for the bottom contour (reversed half of the R25 circle) and for the ring with its hole, Direction 2 | volume after every feature against closed forms; saved region uses; sketch 3 not consumed; bounds |
| `courseT6Tutorial2OpenCutSides` | T6 Tutorial 2, features 1–2 | Open-chain cut Through All into the part; edit to flip the side | default side 232000 mm³. Flipped with one Through All: preview refused, Accept disabled, a diagnostic shown. Both directions Through All: 18000 mm³. Undo/redo between the two sides |

## Defect found: Accept refused the course draft

The first native run of `courseT5Tutorial1Draft` previewed correctly, but Accept was
refused:

> `InvalidProject: Model delta provenance disagrees with exact replay`

- **What happens on Accept.** The project store replays the exact evaluation and requires
  the same modeling provenance as the preview.
- **Cause.** Evaluating the 35° course draft four times in one process gave the same
  history records each time, but the order of their `generated` and `modified` token
  lists changed. Those lists come from OCCT Boolean `Generated()`/`Modified()`, which
  follow map order keyed by shape addresses. The swept-draft fallback is the first path
  that makes long Boolean history lists, so the course model exposed it.

Fix:

1. `tokens()` in `src/geometry/occt/Part.cpp` sorts each list.
2. The swept draft's own `modified` list (`DraftSweep.cpp`) is sorted.
3. `ProjectStore` compares stored and replayed provenance with those lists treated as
   sets (`sameProvenance()`). Projects saved before this change, with lists in OCCT
   order, still open.

Every reader of those lists already used them as sets.

**Regression.** `cm5.course_t5` now evaluates each 35° draft four times and requires
byte-identical provenance. With `Part.cpp` and `DraftSweep.cpp` restored to `02e6389`, it
fails (`red-check-provenance.txt`). With the fix it passes.

## Verification

- **Native:** `cm5_workflow_contracts` with `CAD_NATIVE_TEST=1` on Cocoa, at
  `QT_SCALE_FACTOR` .5, .625, .75, .875 and unset. The test checks the device pixel
  ratio it expects, 1.0 to 2.0.
  - 19 of 19 passed at every scale (17 slots plus init and cleanup), exit 0.
  - About 91–94 s per scale.
  - Logs: `workflows-native-<percent>.txt`; the runner is `native-run.sh.txt`.
- **Offscreen:** the five course slots also passed in the default test platform before
  the native runs.
- **Full suite** (`ctest --preset macos-debug -j2`, `ctest-run.txt`): 132 of 132 enabled
  tests passed. `harness.deliberate_failure` is Disabled by design. Total 611.53 s.
- **Clang analyzer** on `Part.cpp`, `DraftSweep.cpp`, `ProjectStore.cpp`,
  `workflow_contracts_cm5.cpp`, `course_t5.cpp` and `course_t6.cpp`: exit 0
  (`static-analysis.txt`). Its first run flagged `s.client` after a `QVERIFY`, which the
  analyzer does not treat as a return. The helpers now use the explicit
  `QFAIL`/`return` pattern of the existing slots.
- **Pinned format, `check_architecture.py`, `check_core_modeling.py`,
  `check_source.py`, `check_isolation.py`, `check_specs.py` and `git diff --check`:**
  Pass.

Artifacts: [`artifacts/core-modeling/cm5-e2-native-course-20261206/`](artifacts/core-modeling/cm5-e2-native-course-20261206/).

Not run: drawing the course sketches through the native sketch tools, Windows, Linux,
the physical 8 GB baseline, installed or signed builds, physical input devices, and the
deferred gates 6.1b, 6.4c and 7.4c. The native runs use synthetic Qt input.
