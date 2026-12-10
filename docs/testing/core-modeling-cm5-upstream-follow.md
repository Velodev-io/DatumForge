# CM5 — References follow upstream edits: verification

Date: 9 December 2026. Branch: `review/cm5-upstream-follow-20261209`, from `main` at
`73487c2`. Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10,
OCCT 7.9). Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c
and 7.4c remain Blocked and were not run.

The behaviour, the reasons for it and the alternatives not taken are in the
[decision](../decisions/core-modeling-cm5-upstream-follow.md). Artifacts:
`docs/testing/artifacts/core-modeling/cm5-upstream-follow-20261209/`.

## Status

- **Production implementation:** a reference to a face, edge or vertex of a feature's
  result follows an upstream edit when that result keeps its topology and the match is
  unique (`src/geometry/occt/TopologyFollow.cpp`). Preview, Accept and reference
  inspection use the accepted model. Accept stores the followed token and rebuilds from
  the stored model alone.
- **Verified on the available Mac:** engine, store and native cases below, the full
  enabled suite and five Cocoa scales.
- **Decided, not changed:** the zero start offset (CM-123) and the trimmed over-thick
  open thin wall (CM-142) are intended. Their matrix and register text is corrected.
- **Full acceptance:** Blocked, as before.

## What was tested

### Engine: `cm5.topology_follow` (new)

A 40 × 30 × 10 block raised to 20 high. Every token of its top face, edges and corners
changes; its topology does not.

| Case | Expected | Result |
| --- | --- | --- |
| Top face, top edge, top corner referenced on the 10 high block | Each `Followed` to the shape at z = 20; `topology()` returns that shape | Pass |
| Former result loaded | Once, only because a token was missing | Pass (one load for three references) |
| Evolution records | Three, state `Followed` | Pass |
| A token still present | `Direct`; the former result is never loaded | Pass |
| A hole drilled through the raised block | Topology changed: `Missing`, `ReferenceMissing` | Pass |
| Two like blocks, both raised | Each top face has a twin: `Missing` | Pass |
| A wedge whose sloped face turns | Directions differ and, without them, the six faces are alike: `Missing` | Pass |
| Unknown token | Nothing followed | Pass |

### Store: `cm5.course_mutations` (T6 Tutorial 2 base)

| Case | Before this branch | Now |
| --- | --- | --- |
| Cut sketch attached to the base's right face; upright 40 → 50 moves the face from x = 20 to x = 25 | Refused, `ReferenceMissing` | Inspection reports `Followed` and names the face the explicit choice names. Accepted as it stands: 287500 mm³, closed form 287500 mm³. The stored supports equal those of the explicit repair. Undo, redo, recovery, save and reopen pass. |
| The same, repaired explicitly | Accepted | Unchanged: still accepted, and the stale and forged repairs are still refused |
| Pocket ended Up To Surface on the front end face; base Mid Plane 100 → 120 | Refused, `ReferenceMissing` | Inspection `Followed`. Accepted: 294000 mm³, closed form 294000 mm³. Stored intents equal those of the explicit repair. |
| The same pocket ended Up To Vertex at (20, 60, 50) | Not covered | Accepted: 294000 mm³, closed form 294000 mm³ |
| The same pocket ended Offset From Surface, 10 short of the front face | Not covered | Accepted: 295000 mm³, closed form 295000 mm³ |
| Base 100 → 120 under the attached cut sketch | Refused, `ReferenceMissing` (source topology missing) | Still refused with `ReferenceMissing`, now for the cut: the face follows, but the line keeps its place on the face's frame and no longer reaches the part's end (`Open cut endpoints must reach outside the target projection`) |
| A groove splits the supporting face | `ReferenceAmbiguous` | Unchanged |

Each followed accept is one revision. The replay of the stored model and intents equals
the stored provenance, and no stored evolution record is `Followed`.

### Store tests that expected a refusal

These tests changed an earlier feature, expected `ReferenceMissing`, and then repaired
the reference explicitly. Each edit keeps the topology, so each now follows. The tests
now assert that the inspection reports `Followed` with the face, edge or vertex that
the explicit repair names, and they keep the explicit repair.

| Test | Upstream edit | Reference |
| --- | --- | --- |
| `cm5.repair` | Base 10 → 20 deep | Up To Surface end on the top face. A plain Accept now gives the same stored state as the explicit repair. |
| `cm1.model_edge_operands` | Box 40 → 50 wide; then 30 → 35 deep | Converted edge: followed by a plain Accept, and the stored source is the widened edge. Converted vertex: repaired explicitly, inspection `Followed`. |
| `cm8.review` | Shell base 50 → 60 high | Removed top face |
| `cm6.workflow_contracts` (`persistenceAndReconstruction`) | Base 50 → 60 wide | Hole placement face |

### Native: `cm5.course_rows`

The upstream scenario of three rows is now accepted. The base's Mid Plane 100 → 120 is
accepted in one revision, the feature's reference changes token and nothing else of the
feature changes, and the volume grows by the base's fifth (60000 mm³):

| Row | Feature | Result |
| --- | --- | --- |
| CM-121 | Pad started on the upright's right face | Accepted; volume + 60000 mm³ |
| CM-122 | Pad started at the vertex (20, 60, 50) | Accepted; volume + 60000 mm³ |
| CM-148 | Both end faces drafted 5° outward | Accepted; the draft names both moved faces; volume + 60000 mm³; the top of each end reaches z = ±(60 + 60 tan 5°) |

The other rows' scenarios are unchanged.

## Results

| Check | Result |
| --- | --- |
| Full suite, `ctest --preset macos-debug -j2` | 141 of 141 enabled tests passed in 767 s (142 registered; `harness.deliberate_failure` is disabled by design). `cm5.course_mutations` 113 s, `cm5.course_rows` 56 s, `cm5.drawn_courses` 89 s, `cm5.workflow_contracts` 60 s. |
| Native on Cocoa, five scales | See [below](#native-runs). |
| Clang static analysis | Clean on the 12 changed C++ sources. |
| Format and structure | Pinned clang-format, architecture, core-modeling, isolation, source and specification checks pass; `git diff --check` is clean. |

An earlier full run, with four parallel jobs and before the tests were updated, failed
the five tests listed above. Each expected the old refusal.

### Hosted CI

Pull request #10, Actions run 48351308399 on commit `2724bec`, headless and without the
hardware-only benchmark. In the first attempt Linux and Windows passed, and the macOS job
was cancelled because no hosted runner took it. GitHub's capacity notice was on the
run. Only that job was rerun on 10 December 2026, and it passed.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 140 of 140 | 809 s |
| macOS arm64 (rerun) | 140 of 140 | 1,235 s |
| Windows x86_64 | 140 of 140 | 1,537 s |

### Native runs

`cm5_course_rows`, `cm6_workflow_contracts` and `cm5_workflow_contracts` ran with
`CAD_NATIVE_TEST=1` at 100, 125, 150, 175 and 200 % effective scale, on the final
source. The runner is `native-run.sh.txt`; the per-scale outputs and `native-summary.txt`
are in the artifacts folder.

| Executable | Slots per scale (QtTest totals) | Result at 100, 125, 150, 175, 200 % | Time per scale |
| --- | --- | --- | --- |
| `cm5_course_rows` | 14 (16) | Passed at every scale | 113 to 119 s |
| `cm5_workflow_contracts` | 18 (20) | Passed at every scale | 104 to 109 s |
| `cm6_workflow_contracts` | 6 (8) | Passed at every scale | 45 to 47 s |

`cm5_workflow_contracts` has no source change; it ran because the store and engine
paths it uses changed. `cm5_drawn_courses` and `cm1_model_edge_native` were not run
natively; they pass in the full suite above on the offscreen platform.

### Falsification

With `followTopology` made to return no token, the five affected tests fail:
`cm5.topology_follow`, `cm5.course_mutations`, `cm5.repair`, `cm8.review` and
`cm1.model_edge_operands` (`falsification.txt`). Restored, they pass.

## Coverage register

Rows CM-121, 122, 126, 127, 128 and 148 now say that the reference follows. CM-123 and
CM-142 state the decided behaviour. Every row stays Blocked for full acceptance. Not
exercised natively: following for CM-126, 127 and 128 (store only), and candidate
repair on a course model.

## Limits

- Following needs the referenced result to keep its topology. A sketch change that adds
  or removes an edge of the profile, or an edit that splits or merges faces, still
  needs an explicit replacement.
- A symmetric result is not followed if the referenced shape has a twin. This includes
  two like bodies, and the six faces of a block whose face directions changed.
- Faces are matched by structure and direction, not by how the feature made them. A
  reversed extrusion is not tested.
- A sketch on a followed face keeps its place on the face's frame. Following does not
  add relations to the face's edges.
- Legacy module-4 fillet and chamfer edge lists are not changed.

## Not run

Windows and Linux desktop sessions, the physical 8 GB baseline, input devices and
assistive technology, a person at the mouse, and installed builds.
