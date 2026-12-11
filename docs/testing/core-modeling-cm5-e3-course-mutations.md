# CM5.e.3 — Upstream and failure mutations on the course models

Date: 8 December 2026. Branch: `review/cm5-e3-course-mutations-20261208`, from `main`
at `e6b0811`. Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10,
OCCT 7.9). Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c
and 7.4c remain Blocked and were not run.

> **Superseded in part on 9 December 2026.** Face, edge and vertex references now follow
> an upstream edit that keeps the referenced result's topology
> ([decision](../decisions/core-modeling-cm5-upstream-follow.md),
> [verification](core-modeling-cm5-upstream-follow.md)). The refusals recorded below for
> such edits were true of the source they were run on; `cm5.course_mutations` now
> expects the edits to follow.

## Why this was redone

Step e.3 was ticked on the strength of one case,
`WorkflowContractsCM5::upstreamMutationAndReopen`: a 30 × 20 rectangle changed to
40 × 20 under a blind extrude. That is a stand-in, like the cases CM5.e.1 and e.2
replaced on 6 December 2026. It changes one sketch dimension and covers none of the
other mutations e.3 names. This record replaces it with mutations of the actual T5 and
T6 course models. The stand-in case is kept.

## Status

| Layer | Status |
| --- | --- |
| Experiment | None. |
| Production implementation | One change: a planar sketch may be attached to a face of a modeling intent ([below](#defect-found-a-sketch-could-not-be-attached-to-a-feature-face)). Everything else exercised here already existed. |
| Engine and store verification | Pass on the available Mac: `cm5.course_mutations`, seven course scenarios through `ProjectStore`. |
| Native verification | Pass on the available Mac for one scenario: `courseT6Tutorial1UpstreamEditAndRestart` at five effective Cocoa scales, with synthetic Qt input. The other scenarios are not replayed natively. |
| Full acceptance | Blocked: the course sketches are seeded, the supports that carry the reference-ended features are generated, the open limits below, CM5.e.5, and the platform, device and resource gates. |

## What is mutated

`tests/core_modeling/course_mutations.cpp` (CTest `cm5.course_mutations`) drives the
project store directly: `SetModelSupports`, the reference-candidate queries,
`ResolveModelingReference`, `ResolveSupportReference`, undo, redo, recover, save and
open. It uses the course builders of `CourseT5.hpp` and `CourseT6.hpp`.

- **Seeded.** The course sketches are installed, not drawn (as in CM5.e.2). A dimension
  edit rebuilds the course sketch with the changed dimension and keeps every sketch and
  entity identity, which is what a dimension edit does.
- **Every accepted mutation** must:
  - raise the revision by exactly one;
  - store the intents it was given;
  - store modeling provenance equal to a fresh exact replay of the same model;
  - measure to a closed form or to the kernel-free oracle of `CourseT5.hpp`.
- **Every refused mutation** must fail with the named error code and leave the feature
  state, the revision and the measured volume unchanged.
- **Undo and redo** must return the earlier and the later feature state and volume.
- **Restoration** is checked after each group: close without saving and recover the
  project, then save, close and open the saved file. Feature state and volume must be
  equal each time.

Volumes are in mm³. Unless noted, the closed form and the engine agree to 1e-9
relative.

### T6 Tutorial 1 — shared sketch dimensions and body stages

| Mutation | Result |
| --- | --- |
| Sketch 3, used by features 2, 3 and 4: height 110 → 125 and hole Ø25 → Ø30 | All three features follow. 283556.124607, bounds to y = 150 mm. Depths, operations and contour choices unchanged. |
| The ring's two directions split into two features; the second targets the stage of the first | Same solid. |
| The first of those deleted while the second still targets it | Refused: `ReferenceMissing` (model source is missing). |
| The second retargeted to the stage of feature 3 | 268476.479870. |
| Wrong target: a stale stage | Refused: `ReferenceMissing` (not the current target stage). |
| Wrong target: a body that the stage did not produce | Refused: `ReferenceMissing`. |
| Wrong target: a later stage | Refused: `DependencyCycle`. |
| Invalid solid: feature 3 ordered before feature 2 | Refused: `InvalidGeometry` (Boolean misses or disconnects the target). |
| Invalid solid: hole Ø25 → Ø50, touching the ring's outer circle | Refused: `InvalidGeometry`. |
| Invalid solid: height 110 → 50, which removes the bottom contour | Refused: `InvalidGeometry`. |

### T6 Tutorial 2 — the cut sketch on the base's right face

The course draws the cut's line on the right face of the base. Here the cut sketch is
attached to that face of the first feature, which needed the production change below.

| Mutation | Result |
| --- | --- |
| Course model | 232000. |
| Side flipped with one Through All | Refused: `InvalidGeometry`. |
| Line shortened so that it ends inside the face | Refused: `ReferenceMissing` (open cut endpoints must reach outside the target). |
| Base Mid Plane 100 → 120, a feature edit that moves the supporting face | Refused: `ReferenceMissing`. See open limit 2. |
| The same edit with the cut sketch on its own frame, the line left in place | Refused: `ReferenceMissing` (open cut endpoints must reach outside the target). See open limit 3. |
| Upright 40 → 50: the supporting face moves from x = 20 to x = 25 | Refused: `ReferenceMissing` (source topology is missing; choose a replacement explicitly). Nothing is guessed. |
| Candidates inspected, then nothing committed (cancel) | State `Missing`. No change. |
| Repair with a stale fingerprint | Refused: `StaleRevision`. |
| Repair with a replacement that is not a candidate | Refused: `InvalidInput`. |
| `ResolveSupportReference` naming the moved face | One revision. The sketch follows the face: 287500. Through All and the side stay as accepted. |
| A groove splits the supporting face, and the sketch is moved to the grooved stage | Refused: `ReferenceAmbiguous`. State `Split`, two candidates. |
| One of the two pieces chosen explicitly | Accepted: 284125. A support-evolution record is stored. |

### T6 Tutorial 2 base — reference-ended features

The course has no dimensioned reference-ended example. These supports are **generated**
on the course base profile and are not course steps.

| Mutation | Result |
| --- | --- |
| A 10 × 10 pocket cut Up To Surface, ended on the base's front end face | Accepted. |
| Mid Plane 100 → 120: the end face moves | Refused: `ReferenceMissing`. Candidates: state `Missing`. |
| Repair with a forged replacement | Refused: `InvalidInput`. |
| `ResolveModelingReference` naming the moved face | One revision: 294000. The pocket is 60 deep, with no stored depth. |
| Pocket moved off the limiting face | Refused: `ReferenceMissing` (limiting support does not cover the profile). |
| Base: Direction 2 Blind 50, Direction 1 Up To Surface an offset plane 50 in front, 5° draft | Oracle 226948.209317 = engine. |
| Datum offset 50 → 70 | Direction 1 follows the plane: 256318.726446. Direction 2 depth and the 5° draft unchanged. |
| Plane moved behind the sketch | Refused: `ReferenceMissing`. |
| End plane hinged at 10°, then 20° (Angle datum, no draft) | Volume stays 250000: the section is symmetric about the hinge, so its first moment about the hinge is zero. The far end reaches z = 55.2898 mm, then 60.9191 mm. |
| Right half of the base 5 wider under the hinged plane | 277452.208360 = closed form. |
| Hinge at 60° | Refused: `ReferenceMissing` (support fails to cover the profile footprint). |
| Hinge sketch deleted | Refused: `ReferenceMissing`. |

### T5 Tutorial 2 — the revolve axis

| Mutation | Result |
| --- | --- |
| Construction centreline 10 mm lower | Pappus 666803.040724 = engine. Bounds y −105 to 85 mm, z ±95 mm. The 270° angle unchanged. |
| Outer diameter 170 → 180 | 603185.789489. |
| Axis changed to the section's vertical line at x = 60 | 1677610.477020. |
| Axis changed to a DatumAxis on X | Equal to the course solid. |
| Axis through the section | Refused: `InvalidGeometry`. |
| Axis not coplanar with the profile (Z) | Refused: `InvalidInput`. |
| Axis datum deleted; axis curve unknown | Refused: `ReferenceMissing`, both. |

### T5 Tutorial 3 — the 3 mm wall

| Mutation | Result |
| --- | --- |
| Centre distance 60 → 80 | Oracle 23880.325203 = engine. The 3 mm thickness and Mid Plane 20 unchanged. |
| Thickness 3 → 2 | Accepted against the oracle. |
| Thickness 3 → 5 inward: the two hooks fill solid | 36726.480871 = closed form (below). |
| 3 mm wall outward | 25640.213907. |
| 8 mm inward: the core separates | Refused: `InvalidGeometry` (thin offset changed branch count). |
| 4.5 mm outward | Refused: `InvalidGeometry` (thin offset failed or collapsed). |

### T5 Tutorial 1 — the drafted boss

Direction 1 is Blind 10 at 35° inward and Direction 2 is Blind 15, as in the course.
The oracle and the engine agree to 1e-7 relative on this swept draft.

| Mutation | Result |
| --- | --- |
| Direction 2 15 → 22 | 160246.7017. Direction 1 and its 35° draft unchanged. |
| Hub hole Ø13 → Ø11 | 161624.8067. |
| Start changed from the sketch plane to an offset of 5 mm | Same volume. Bounds z −17 to 15 mm. The drafted section 9.5 mm from the start equals the oracle. |
| Direction 1 30 mm at 35° | Refused: `InvalidGeometry` (draft closes the profile before the requested depth). |
| Start on a plane that does not exist | Refused: `ReferenceMissing`. |
| Direction 2 ended on a reference plane | Refused: `ResourceLimit`. See the open limits. |

## Native replay

`WorkflowContractsCM5::courseT6Tutorial1UpstreamEditAndRestart` seeds the T6 Tutorial 1
sketches and its four features, then, through the native panels:

1. Opens sketch 3 in the sketch panel, selects the hole and changes its radius from
   12.5 to 15 mm. The preview is ready and the revision is unchanged until Finish.
2. Finishes the sketch. One revision; the intents are unchanged; a fresh worker
   `MeasurePart` equals the closed form for a Ø30 hole.
3. Undoes and redoes the edit.
4. Edits feature 4 in the feature panel with a 45° inward draft. Accept is disabled and
   a diagnostic is shown. Cancel leaves the revision, the intents and the volume
   unchanged.
5. Restarts the worker process. The revision, the document records and the measured
   volume are equal, and undo and redo still work.
6. Saves, closes and reopens the project.

The reference repairs, the datum edits, the revolve axis changes and the thin and draft
mutations are **not** replayed natively. Native reference repair is covered only by the
existing box stand-in `t8StandaloneDraftAndRepair`.

## Defect found: a sketch could not be attached to a feature face

The course cut sketch sits on a face of the base. `SupportDefinition::graph()` refused
that model with `ReferenceMissing: Model source is missing`. Modeling intents are
stored beside the supports, not inside them, so the validator did not know the
feature's stage. Commit `0ea8e4d` had already let 3D sketches and derived curves name
an intent's face, edge or vertex, with the worker checking the reference against the
full graph. Planar sketches were left out.

Fix: the same rule now covers planar sketches (`src/model/Supports.cpp`). Datum planes
and axes on an intent's face are still refused; that case was not tested and is not
changed.

**Regression.** `cm5.course_mutations` builds the T6 Tutorial 2 cut on the face. With
`Supports.cpp` restored to `e6b0811` it fails at that step
(`red-check-attachment.txt`, exit 1). With the fix it passes.

## Test oracle correction

For the 5 mm wall the kernel-free `sectionArea` oracle of `CourseT5.hpp` gave a core of
359.692 mm²; the engine gave 356.711 mm². The engine is right. The oracle moves each
segment inward and is exact only while the offset loop keeps its shape. At 5 mm the
R3 hook arcs vanish and the neighbouring edges meet in a new corner, which the oracle
over-counts by about 3 mm².

- The test now uses a closed form for that core (`bridgeCore`): 356.710803888 mm².
- An independent count of grid points at least 5 mm inside the outline gives
  356.7096 mm² on a 0.02 mm grid. The test asserts the two agree.
- `CourseT5.hpp` states the oracle's scope. The 3 mm course case is unaffected.

## Open limits found

None of these is fixed here. Limits 1 to 3 are asserted in `cm5.course_mutations`.
Limit 4 is read from the support editor source, and limit 5 from the states the
scenarios report.

1. **A reference-ended direction on the T5 Tutorial 1 profile is refused** with
   `ResourceLimit: Topology history projection exceeds 256 KiB`, with or without
   draft. `completeCaps()` checks a reference-ended cap with one Boolean per side face,
   and each is recorded in the part's history. The profile has 30 side faces. That the
   history grows with the square of that count is my reading of the code, not a
   measurement. Leaving those records out would change stored provenance, and existing
   projects with reference-ended features would then fail the replay comparison on
   open. It needs a versioned provenance change. The admission cap is not raised. The
   test asserts the refusal, and the reference-ended cases use the T6 base.
2. **A feature edit that moves a face under an attached sketch has no one-step repair.**
   `ResolveSupportReference` takes no intents and evaluates the stored ones. An edit
   that changes an intent and so moves the face is refused, and the accepted state is
   kept. The test asserts this with the base lengthened from 100 to 120. The repair
   that the test does complete moves the face through a sketch dimension.
3. **The cut line has no relation to the face's edges.** With the cut sketch on its own
   frame, lengthening the base from 100 to 120 leaves the line's lower end inside the
   face, and the cut is refused. The test asserts this. Projected-edge operands are
   open under CM1.
4. **Attaching a sketch to a feature face cannot be authored natively.** The support
   editor lists faces of the legacy features only. This belongs to the open item of
   drawing the course sketches natively.
5. **The lineage state `Ambiguous` is not reached on a course model.** A split face
   reports the `ReferenceAmbiguous` code with state `Split`, which is what the scenarios
   exercise.

## The step, item by item

What the e.3 text in `task.md` asks for, and what this record covers on the course
models.

| Item | Covered | Not covered |
| --- | --- | --- |
| Sketch dimensions | T5 Tutorials 1–3, T6 Tutorials 1–2 | — |
| Datum offset and angle | Offset 50 → 70; hinge 10°, 20°, 60° | — |
| Start support | Start mode changed to an offset; a start on a missing plane refused | A start on a face or vertex that then moves. Those starts have analytical engine fixtures only (`startsAndLimits`). |
| Termination support | End plane moved and hinged; end face moved and repaired; support that no longer covers the profile | Up To Vertex, Up To Body, Up To Next and Offset From Surface ends |
| Body stage | Split, retarget, stale, foreign and later stages | — |
| Revolve axis | Centreline moved; sketch line; datum axis; four refused axes | — |
| Reference-ended features follow new geometry; direction, thickness and draft independent | The other direction's depth, the 5° draft, the reverse and side flags stay as accepted | Thickness: no thin feature here is reference-ended. Thickness independence is checked on the Mid Plane thin wall only. |
| Missing, split and ambiguous topology | `Missing` and `Split`, both repaired | The `Ambiguous` state (open limit 5) |
| Repair and cancel | Both repair commands; inspection without commit; stale and forged repairs | Native repair on a course model |
| Wrong target, offset collapse, invalid solids | All three | — |
| Accepted state and revision preserved; deterministic provenance | Every refusal and every accept | — |
| Worker restart, recovery, saved reopen | Recovery and saved reopen for every scenario; a real worker restart for T6 Tutorial 1 | A worker restart for the other scenarios |

## Verification

- **Course mutations:** `./build/macos-debug/cm5_course_mutations`: PASS, exit 0,
  113 s (`course-mutations.txt`, which lists every accepted value and every refusal).
- **Native:** `cm5_workflow_contracts` with `CAD_NATIVE_TEST=1` on Cocoa, at
  `QT_SCALE_FACTOR` .5, .625, .75, .875 and unset. The test checks the device pixel
  ratio it expects, 1.0 to 2.0.
  - 20 of 20 passed at every scale (18 slots plus init and cleanup), exit 0.
  - About 100–108 s per scale.
  - Logs: `workflows-native-<percent>.txt`; the runner is `native-run.sh.txt`.
- **Offscreen:** the new slot also passed in the default test platform, inside the full
  suite.
- **Full suite** (`ctest --preset macos-debug -j2`, `ctest.txt`): 136 of 136 enabled
  tests passed. `harness.deliberate_failure` is Disabled by design. Total 702.36 s.
- **Clang analyzer** on `Supports.cpp`, `course_mutations.cpp`,
  `workflow_contracts_cm5.cpp`, `course_t5.cpp` and `course_t6.cpp`: exit 0
  (`static-analysis.txt`).
- **Pinned format, `check_architecture.py`, `check_core_modeling.py`,
  `check_isolation.py`, `check_source.py`, `check_specs.py` and `git diff --check`:**
  Pass (`structural-checks.txt`).
- **After the audit:** the two assertions for open limits 2 and 3 were added to
  `course_mutations.cpp` after the runs above. Only the checks that file affects were
  repeated: the test itself, its CTest entry, its Clang analysis, the pinned format and
  the structural checks (`recheck-after-audit.txt`). The full suite and the native
  runs were not repeated; the native binary does not contain that file.
- **Hosted CI** (pull request #7, run 48132407739, commit `623c28a`): Linux x86_64,
  Windows x86_64 and macOS arm64 each passed 135 of 135 tests, headless, with no
  OpenGL and without the hardware-only benchmark. `cm5.course_mutations` took 129 s
  on Linux, 130 s on macOS and 202 s on Windows, against its 300 s timeout. This is
  not a run on a real Windows or Linux machine.
- **Source identity:** `source-sha256.txt`.
- **Red check:** `red-check-attachment.txt`.

Artifacts: [`artifacts/core-modeling/cm5-e3-course-mutations-20261208/`](artifacts/core-modeling/cm5-e3-course-mutations-20261208/).

Not run: drawing the course sketches through the native sketch tools, native replay of
the scenarios other than the T6 Tutorial 1 edit, Windows, Linux, the physical 8 GB
baseline, installed or signed builds, physical input devices, and the deferred gates
6.1b, 6.4c and 7.4c. The native runs use synthetic Qt input.
