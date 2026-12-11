# CM5.e — Native builds for the coverage rows that had none

Date: 9 December 2026. Branch: `review/cm5-e-coverage-rows-20261209`, from
`review/cm5-e-native-course-sketches-20261209` at `7689825`. Platform: the available Mac
only (Apple Silicon, macOS 27.2.1, Qt 6.10, OCCT 7.9). Windows, Linux, the physical 8 GB
baseline and the deferred gates 6.1b, 6.4c and 7.4c remain Blocked and were not run.

> **Decided on 9 December 2026.** The three differences listed under
> [Where the product differs](#where-the-product-differs-from-the-stated-requirement)
> were decided by the user: references now follow an upstream edit that keeps the
> referenced result's topology, and the zero start offset and the trimmed over-thick wall
> are intended ([decision](../decisions/core-modeling-cm5-upstream-follow.md),
> [verification](core-modeling-cm5-upstream-follow.md)). The scenarios for CM-121, 122
> and 148 in `cm5.course_rows` now expect the upstream edit to be accepted.

## What this closes

Fourteen of the 29 CM5 coverage rows had no accepted native build on a course model.
Six of them reached the panel or a preview and were discarded, seven had no native test
at all, and standalone draft had a box stand-in only.

Each of the fourteen now has a feature that is built through the FeaturePanel, accepted,
measured exactly, undone, redone, put through one upstream change or one refused
setting, saved, closed and reopened: thirteen on a course sketch or a course body, and
one (open thin) on a generated example, because the course gives no dimensioned one.

**None of the fourteen is a step the course performs.** The five dimensioned tutorials
(T5 Tutorials 1–3, T6 Tutorials 1–2) do not use these variants. CM5.e.1 and e.3 found no
dimensioned course example of them; the course pages the register maps them to were not
read again for this work. So each build here either changes one setting of a course
feature or adds one feature to a course body, and says which. This is native evidence
that the variant works on course geometry. It is not a course replay.

The scenarios found three places where the product does not do what the coverage
matrix states as the requirement. They are [listed below](#where-the-product-differs-from-the-stated-requirement)
and were not changed.

Full acceptance stays Blocked: the limits below and the platform, device and resource
gates are open.

## Status

| Layer | Status |
| --- | --- |
| Experiment | None. |
| Production implementation | Unchanged. No production source changed on this branch. |
| Engine and store verification | Unchanged. The engine and store tests of CM5.e.1 and e.3 still pass in the full suite. |
| Native verification | Pass on the available Mac: `cm5.course_rows`, 14 slots, in the full suite on the offscreen platform and at five effective Cocoa scales. Input is synthetic Qt widget input. |
| Full acceptance | Blocked: the [limits](#limits-and-what-is-not-covered) below, and the platform, device and resource gates. |

## Method

`tests/core_modeling/course_rows_cm5.cpp` (class `CourseRowsCM5`, CTest
`cm5.course_rows`) uses the session and FeaturePanel helpers of
`tests/core_modeling/NativeCM5.hpp`. Each slot:

1. starts a disposable worker session with a new Part and seeds the sketches, as the
   CM5.e.2 slots do (drawing the course sketches is `cm5.drawn_courses`);
2. builds the course body through the panel where the row needs one;
3. fills the panel for the variant, previews and accepts;
4. checks the saved intent, and a fresh exact `MeasurePart` against a closed form to
   1e-9 relative, with the bounds where they show the variant;
5. undoes and redoes;
6. applies the row's scenario: an upstream edit or an edit of the feature that must
   rebuild to a closed form, or a setting that must be refused with the accepted model,
   its revision and its volume unchanged;
7. saves, closes and reopens, and requires the same intents and volume.

**Choosing a face or a vertex.** The worker sends the panel every reference it may use,
with the exact plane or point of each. A slot finds the body face by its plane (for
example the planar face in x = 20) or the vertex by its position, requires exactly one
match, and selects that entry in the panel's reference list. The one body is chosen by
its role. Nothing is picked by list position.

**Check that the assertions bite.** Three expected values were made wrong on purpose
(the thin-revolve offset 1 → 1.001 mm, the Up To Body volume, and the Up To Vertex
target). All three slots failed. The source was then restored; the excerpt is
`falsification.txt` in the artifact folder. This was run before the scenarios were
added; the three assertions are the same in the final source.

## What is built

Body used by eight rows: the **T6 Tutorial 2 base**, built as the course builds it
(Front Plane, Mid Plane 100; 250000 mm³). It spans x = ±30 at the bottom and ±20 over
the upright, y = 0 to 60, z = ±50. The "pad" is a 20 × 20 rectangle sketched on a plane
normal to X.

### One setting of a course feature changed

| Row | Variant | Slot | Course feature | Change | Exact result |
| --- | --- | --- | --- | --- | --- |
| CM-123 | Offset start | `offsetStartOnT5Tutorial3` | T5 Tutorial 3: hooks, Mid Plane 20, thin 3 mm inward | Start offset 5 mm | Same volume as the course feature; the body spans z = −5 to 15 instead of ±10. |
| CM-139 | Midplane thin thickness | `midplaneThinOnT5Tutorial3` | The same | The 3 mm wall split about the outline | (outline moved out 1.5 mm − outline moved in 1.5 mm) × 20. |
| CM-140 | Independent two-direction thickness | `twoDirectionThinOnT5Tutorial3` | The same | 3 mm inward and 1 mm outward | (outline moved out 1 mm − outline moved in 3 mm) × 20. The swapped pair (1 in, 3 out) is a different volume. |
| CM-143 | Thin revolve | `thinRevolveOnT5Tutorial2` | T5 Tutorial 2: the section revolved 270° about its centreline | A 1 mm wall inside the outline, not a solid | 1.5π × (first moment of the section − first moment of the section moved in 1 mm) = 133360.608 mm³. |

### One feature added to a course body

| Row | Variant | Slot | Body | Added feature | Exact result |
| --- | --- | --- | --- | --- | --- |
| CM-121 | Surface/face start | `surfaceStartOnT6Tutorial2` | T6 Tutorial 2 base | Pad sketched on the Right Plane, started on the upright's right face (x = 20), Blind 15 | +6000 mm³; the body reaches x = 35. |
| CM-122 | Vertex start | `vertexStartOnT6Tutorial2` | The same | The pad started at the station of the upright's corner (20, 60, 50), Blind 12 | +4800 mm³; reaches x = 32. |
| CM-126 | Up To Vertex | `upToVertexOnT6Tutorial2` | The same | The pad from the Right Plane to the station of the base's corner (30, 0, 50) | +4000 mm³: the 10 mm that stands out of the upright. No depth is saved. |
| CM-127 | Up To Surface | `upToSurfaceOnT6Tutorial2` | The same | Pad sketched at x = 60, run back to the upright's right face | +16000 mm³; reaches x = 60. |
| CM-128 | Offset From Surface | `offsetFromSurfaceOnT6Tutorial2` | The same | 20 × 20 pocket cut from the right face's plane towards the left face (x = −20), 10 mm from it; then the accepted feature edited to the other side | Reversed offset: −12000 mm³ (a 10 mm wall is left). Unreversed: −16000 mm³ (through). |
| CM-129 | Up To Body | `upToBodyOnT6Tutorial2` | The same | A taller pad (y = 5 to 45) from x = 60 back to the body | +31750 mm³: it ends on the upright above y = 10 and on the 45° face below it. |
| CM-130 | Up To Next | `upToNextOnT6Tutorial2` | The same | A pad over y = 2 to 30 from x = 60 back to the first of the target it meets | +21760 mm³, across the same two faces. No reference and no depth are saved. |
| CM-137 | Revolve cut | `revolveCutOnT5Tutorial2` | T5 Tutorial 2, revolved 270° as in the course | A groove 10 wide and 5 deep in the diameter 80 step: a rectangle revolved 360° about a centreline on the course axis, Cut | −1.5π × 1875 = −8835.729 mm³ (Pappus on the part of the rectangle inside the step). |
| CM-148 | Standalone draft | `standaloneDraftOnT6Tutorial2` | T6 Tutorial 2 base | Both end faces (z = ±50) drafted 5° about the bottom face, pulled along the upright's edge line (+Y); then the accepted draft edited to lean outward | Inward: 250000 − 12656.693 mm³, ends still at z = ±50 on the bottom face. Outward: 250000 + 12656.693 mm³, ends at z = ±55.249 at the top. |

The draft change is tan 5° × (∫₀¹⁰ (60 − 2y) 2y dy + ∫₁₀⁶⁰ 40 · 2y dy) =
tan 5° × (14000/3 + 140000).

### Generated example, no course model

| Row | Variant | Slot | Example | Exact result |
| --- | --- | --- | --- | --- |
| CM-142 | Open thin profile | `openThinOnT6Tutorial2Outline` | The T6 Tutorial 2 outline without its bottom line, as an open chain of five lines; Mid Plane 100; a 2 mm wall split about the chain | Chain length (2√200 + 140 mm) × 2 × 100 = 33656.854 mm³; the top is at y = 61. |

T5 describes open thin in text only (page 40). This is the same generated example that
`cm5.course_generated` checks in the engine, now built through the panel.

## Scenario per row

"Upstream" is an edit of an earlier feature. "Edit" is an edit of the feature itself.
A refused edit is previewed, must leave Accept disabled with the stated error, and after
Cancel the revision, the saved intents and the exact volume must be as before.

| Row | Scenario | Result |
| --- | --- | --- |
| CM-121 | Upstream: the base's Mid Plane 100 → 120, which changes the face the pad starts on | Refused: `ReferenceMissing`. The start does not follow by itself. |
| CM-122 | Upstream: the same edit, which moves the vertex the pad starts at | Refused: `ReferenceMissing`. |
| CM-123 | Edit: start offset 5 → −5 | Accepted: the same volume; the body spans z = −15 to 5. |
| CM-126 | Edit: the direction turned, so the vertex is behind the start | Refused: `ReferenceMissing`. |
| CM-127 | Edit: the direction turned away from the face | Refused: `ReferenceMissing`. |
| CM-128 | Edit: the other side of the face (above); then an offset of 50 into the body, which puts the end in front of the start | The other side is accepted. The 50 mm offset is refused: `ReferenceMissing`. |
| CM-129 | Upstream: the base's Mid Plane 100 → 120 | Accepted: the pad still ends on the longer body, 300000 + 31750 mm³. |
| CM-130 | Edit: the direction turned away from the body | Refused: `ReferenceMissing`. |
| CM-137 | Upstream: the course revolve 270° → 180° | Accepted: the groove is cut again, π × (first moment − 1875) = 341255.502 mm³. |
| CM-139 | Edit: a 30 mm wall, thicker than the hooks; then the depth changed from Mid Plane 20 to Blind 20 | The 30 mm wall is refused: `InvalidGeometry`. Blind 20 is accepted: the same wall and volume, on one side of the sketch plane (z = 0 to 20). |
| CM-140 | Edit: the inward thickness 3 → 2, the outward one untouched | Accepted: 2 mm in and still 1 mm out; the volume of that wall. |
| CM-142 | Edit: a 50 mm wall, whose inner sides run into each other (the uprights are 40 apart) | Accepted, not self-intersecting: the inner side is trimmed where the two feet's offsets cross. 803566.017 mm³, the area of that nine-point polygon × 100. |
| CM-143 | Edit: a 2.5 mm wall, half the 5 mm steps; then the angle 270° → 180° | The 2.5 mm wall is refused: `InvalidGeometry`. 180° is accepted: two thirds of the volume. |
| CM-148 | Edit: outward (above); then 45° inward, which brings the ends together; then upstream, the base's Mid Plane 100 → 120 | Outward is accepted. 45° is refused: `InvalidGeometry`. The upstream edit is refused: `ReferenceMissing`. |

## Where the product differs from the stated requirement

The coverage matrix states an expected result and an upstream or repair scenario for
each row. Those columns are the requirement, not evidence. Three of them do not hold as
written. Nothing was changed to make them hold; each needs a decision.

1. **A feature that references a body face or vertex does not follow an upstream change
   to it** (CM-121, 122, 126, 127, 128, 148; the matrix says the start or end "shifts",
   "updates" or "rebuilds").
   - Editing the base's depth changes its faces and vertices, even the ones that stay in
     the same plane. The edit is then refused with `ReferenceMissing: Source topology is
     missing; choose a replacement explicitly`, and the accepted model stays.
   - The reference has to be replaced explicitly. That is exercised through the store
     in CM5.e.3 (`cm5.course_mutations`). The panel does not offer it for this case: its
     repair replaces a reference of the feature being edited, and here the feature
     being edited is the base while the broken reference belongs to a later feature.
   - Ends on a body (Up To Body, Up To Next) do follow, and so do ends on a sketch or
     datum plane (`cm5.store`, `cm5.course_mutations`).
2. **A zero start offset is not rejected** (CM-123; the matrix says "zero offset
   rejected"). The intent contract accepts any distance from −1000 to 1000 m, and a
   start offset of 0 builds the same body as a sketch-plane start. Seen while probing;
   the test does not assert it.
3. **An over-thick open thin wall is not rejected** (CM-142; the matrix says
   "self-intersecting offset ribbon rejected"). The wall is never built
   self-intersecting: the offset is trimmed and the result is the true thick wall, which
   the slot checks against a hand-built polygon. Whether a refusal is wanted instead is
   open.

Also seen while probing, and consistent with the above: a thin revolve wall of 6 mm on
the T5 Tutorial 2 section, thicker than its 5 mm steps, is accepted and fills those
steps solid, while exactly 2.5 mm is refused.

## Coverage effect

- **28 of 29** rows now have an accepted native build on a course sketch or a course
  body: the 15 that had one, and CM-121, 122, 123, 126, 127, 128, 129, 130, 137, 139,
  140, 143 and 148.
- **CM-142** has an accepted native build on a generated example only.
- Of the 28, the 15 earlier rows are course steps. The 13 new ones are variants on
  course geometry, as the tables say.
- No row is left at "panel only", "preview only" or "none".
- Each of the fourteen has one upstream change or refused setting, natively.

## Limits and what is not covered

1. **Not course steps.** See above. The course has no dimensioned example of any of
   the fourteen.
2. **Sketches are seeded**, as in CM5.e.2. The pads and the groove are rectangles. The
   course sketches themselves are drawn natively in `cm5.drawn_courses`.
3. **References are chosen in the panel's lists, not in the viewport.** A list entry
   reads `Face` or `Vertex` and the last eight characters of its token, which does not
   tell a person where it is. The test identifies the entry by the worker's exact
   geometry. Picking these references with the pointer in the viewport is not exercised.
4. **Planar faces only.** A start or an end on a curved face is covered by the engine
   tests (`curvedLimits()`), not natively.
5. **A face must cover the whole profile.** The engine ends a feature on the selected
   face itself, not on its extended plane, so each pad here lies within the face it
   uses. An open-profile cut ended on a face was not tried.
6. **Offset From Surface follows the face's normal.** Unreversed, the end is on the
   outward side of the face; for the far face of a body that is beyond it. The engine
   test for a plane reference has the same rule. Whether SolidWorks chooses the default
   side this way was not checked.
7. **One scenario per row, and no native repair.** Each row has the one scenario in
   the table above. Not replayed natively for these rows: replacing a missing reference
   (the candidate repair), a deleted reference, a target body that is deleted, a groove
   that misses its target. The candidate repair is covered natively only by the box
   stand-in `t8StandaloneDraftAndRepair`, and through the store by
   `cm5.course_mutations`.
8. **Viewport handles are not used in these slots.** Values are typed.
9. **Few values per row.** Each variant is built at one set of values, plus those of
   its scenario.

## Test layout

The fourteen slots take about 60 s on the offscreen platform and about 116 s on Cocoa. They
are a separate executable, `cm5_course_rows`, with the same offscreen environment and
300 s limit as the other CM5 native tests. `NativeCM5.hpp` was unchanged by this work. It
changed afterwards, for hosted CI ([below](#hosted-ci-pull-request-8)).

## Verification

All on the available Mac, on the final source of the branch. Artifacts:
`docs/testing/artifacts/core-modeling/cm5-e-coverage-rows-20261209/`.

| Check | Result |
| --- | --- |
| Full suite, `ctest --preset macos-debug -j2` | 138 of 138 enabled tests passed in 724 s (139 registered; `harness.deliberate_failure` is disabled by design). `cm5.course_rows` 56 s, `cm5.drawn_courses` 89 s, `cm5.workflow_contracts` 60 s, `cm5.course_mutations` 108 s. |
| Native, `cm5_course_rows` on Cocoa | Passed at 100, 125, 150, 175 and 200 % effective scale: 14 slots each (QtTest totals 16 of 16), 115 to 119 s per scale. |
| Clang static analysis | Clean on the one changed source, `tests/core_modeling/course_rows_cm5.cpp`. |
| Format and structure | Pinned clang-format, architecture, core-modeling, isolation, source and specification checks pass; `git diff --check` is clean. |

`cm5_drawn_courses` and `cm5_workflow_contracts` were not re-run natively: neither
their sources nor any production source changed on this branch. Both pass in the full
suite above on the offscreen platform.

The native runs use `CAD_NATIVE_TEST=1` with the expected device pixel ratio asserted
by the session. The runner is `native-run.sh.txt`.

### Hosted CI, pull request #8

Pull request #8 carries both CM5.e branches. In the first run:

- Linux x86_64 passed all 137 enabled tests, with `cm5.course_rows` at 58 s.
- `cm5.course_rows` also passed on macOS arm64 (90 s) and Windows x86_64 (97 s).
- On both macOS and Windows, `cm5.drawn_courses` failed in the save-and-reopen step of
  its T5 Tutorial 1 slot. The step ran past a 15 s wait: the reopen on macOS, the save on
  Windows.

The cause and the change are described in `core-modeling-cm5-e-native-course-sketches.md`.
Only the save and reopen waits were raised, to 60 s. After the change, `cm5.drawn_courses`,
`cm5.course_rows` and `cm5.workflow_contracts` passed again on the available Mac.

The rerun (Actions run 48262601246, commit `ea4168b`) passed on all three systems,
headless and without the hardware-only benchmark:

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 137 of 137 | 785 s |
| macOS arm64 | 137 of 137 | 1,358 s |
| Windows x86_64 | 137 of 137 | 1,511 s |

Pull request #8 was then merged to `main` at `6af1a9e` on 9 December 2026.

## Not run
- Windows and Linux native sessions, macOS x86_64, the physical 8 GB baseline, input
  devices and assistive technology, and the deferred gates 6.1b, 6.4c and 7.4c. All
  remain Blocked.
- A person at the mouse. All input is synthetic Qt widget input.
- The items under [Limits](#limits-and-what-is-not-covered).
