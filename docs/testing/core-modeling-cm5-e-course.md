# CM5.e.1 — T5 and T6 course fixtures on the actual course profiles

Date: 6 December 2026. Branch: `review/cm5-e-course-20261205`, stacked on `a8de882`.
Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10, OCCT 7.9).
Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c and 7.4c
remain Blocked and were not run.

## Status

| Layer | Status |
| --- | --- |
| Experiment | None. The kernel-free oracle is a test fixture, not a product path. |
| Production implementation | Done: the swept-draft fallback for Blind, Midplane and ThroughAll ([decision](../decisions/core-modeling-cm5-drafted-sections.md)). |
| Engine verification | Pass: `cm5.course_t5` against the kernel-free oracle and course section properties; `cm5.course_t6` against closed forms (below). |
| Native verification | Not run for the course profile. Native course replay is CM5.e.2. |
| Full acceptance | Blocked: e.2, e.5, and the platform, device and resource gates. Open thin, thin revolve and standalone draft have no dimensioned course example (below). |

## What changed

The course feature drafts Direction 1 (10 mm) by 35° inward. Direction 2 is 15 mm
with no draft. Inward is the course default, and the tutorial does not choose Draft
outward.

At 35° the section changes shape partway up, so `BRepOffsetAPI_DraftAngle` refused
the feature in both directions. The section events are:

- holes breaking through;
- a closing neck;
- vanishing arm-tip faces;
- the hub hole reaching the boss.

`sweptDraft()` in `src/geometry/occt/DraftSweep.cpp` now builds the solid when
DraftAngle fails. Every result that built before keeps the same code path.

## Test: `cm5.course_t5` (`tests/core_modeling/course_t5.cpp`)

The oracle is `tests/core_modeling/CourseT5.hpp`. It is plane geometry only and does
not use the kernel. It builds the profile from the course dimensions, then for each
height:

- takes the mitred offset of the profile and drops vanished elements;
- splits the loop at exact self-crossings and keeps the counter-clockwise loops;
- subtracts the hole disks by exact clipping.

It integrates the volume with adaptive Simpson.

| Check | Result |
| --- | --- |
| Profile closes; area | 5782.49074708 mm² |
| Undrafted 25 mm prism: volume, bounds | Pass (1e-9 relative) |
| 10° inward/outward: volume against the oracle, bounds | Pass (1e-7 relative; observed agreement to 12 digits) |
| 35°: plain offset invalid; first event inward 2.75/tan 35 mm, outward 5/tan 35 mm | Pass |
| 35° inward neck closes at 8.0156 mm high | Pass |
| Top section: inward 2 elements dropped, 3 loops; outward 4 dropped, 1 loop; no nesting; loops simple | Pass |
| 35° inward volume | oracle 1.19769266424e-4 m³, engine 1.19769266444e-4 m³ |
| 35° outward volume | oracle 1.69964611338e-4 m³, engine 1.69964611335e-4 m³ |
| Inward sections at 2, 5, 8.5, 9.5 mm | 4716.90120432, 3194.65962831, 1717.18260902, 1382.62059223 mm²; engine equal to 12 digits |
| Outward sections at 5, 8, 9.5 mm | 8346.71601669, 9816.84767599, 10530.5375369 mm²; engine equal to 12 digits |
| Direction 2 section at −7.5 mm | equals the profile area |
| Bounds | outward grows by 10 tan 35 in x and y; inward equals the outline |
| History | all 27 drafted side faces traced, in each direction |

**Red check.** With `ModelingExtents.cpp` restored to `a8de882`, the test fails with
`FAIL: Exact draft construction failed`. With the change it passes.

## Oracle corrections found while making the checks real

- The sampled `simple()` reported crossings between collinear samples of one straight
  element. It is replaced by exact line and arc intersections.
- The inward offset crosses itself once the neck between the notch apex and each R5
  bar fillet closes, at 8.0156 mm high. Green's theorem then counted the folded part
  as negative area. The loop is now split at its crossings, and only
  counter-clockwise loops count. Nested loops return NaN, so the test fails instead
  of returning a wrong area.
- `inside()` cast its ray along +x. Its probe points lay on the profile's mirror line,
  where elements meet, so the parity flipped and the section area jumped by about
  46 mm² between neighbouring heights. The ray now leaves at a slant.
- `overlap()` returned 0 when a loop lay wholly inside a hole disk. It now returns the
  loop's area.

## Suite verification

Artifacts: [`artifacts/core-modeling/cm5-e-course-20261206/`](artifacts/core-modeling/cm5-e-course-20261206/).
Source hashes of the verified files are in `source-sha256.txt` there.

**Run 1** (`ctest-run1-failed.txt`): 129 of 130 enabled tests passed. `cm5.features`
failed with `Expected InvalidGeometry, got :`.

- Its `draftedDirections()` case drafts a 20×10 rectangle 35° inward over 10 mm. The
  whole section closes at 7.14 mm high.
- The fallback built a roof-shaped body that never reached the requested depth, which
  is wrong.
- `sweptDraft()` now refuses with `InvalidGeometry` ("Draft closes the profile before
  the requested depth") when the result does not reach the full extent. Faces may
  still vanish along the way.
- The test was not changed.

**Run 2**, after that fix (`ctest-run2.txt`):

- `ctest --preset macos-debug -j2`: 130 of 130 enabled tests passed, 0 failed.
  `harness.deliberate_failure` is Disabled by design. Total 617.38 s.
- Pinned format (`python3 tools/format_sources.py --write`, then the `format-check`
  target): Pass, 350 sources.
- Clang analyzer on `DraftSweep.cpp`, `ModelingExtents.cpp` and `course_t5.cpp`
  (`python3 tools/static_analysis.py` on a filtered `compile_commands.json`): exit 0,
  no warnings.
- `tools/check_architecture.py build/macos-debug`: Pass.
- `tools/check_core_modeling.py`: Pass, 257 rows, deferred gates preserved.
- `tools/check_isolation.py`, `tools/check_source.py`, `docs/scripts/check_specs.py`
  and `git diff --check`: Pass.

Not run: native course replay (CM5.e.2), Windows, Linux, the physical 8 GB baseline,
and the deferred gates 6.1b, 6.4c and 7.4c.

## T5 Tutorial 3: 3 mm inward thin extrusion (6 December 2026)

Branch `review/cm5-e1-thin-20261206`, stacked on `8b71ac2`. No engine change.

The course defines the feature as follows (pages 38–41, Figures 5-47 and 5-48):

- **Profile:** one closed loop on the Front Plane. Two R18 hooks with R9 bores, centres
  60 apart, each opened by an 8 wide slot at the top. A line tangent to both hooks
  closes the bottom. A line 15 above it joins the hooks through 2× R6 fillets.
- **Extrusion:** Mid Plane, 20 mm.
- **Thin feature:** One-Direction, 3 mm. The default is outward; the tutorial reverses
  it to inward.

`course_t5::tutorial3()` in `CourseT5.hpp` builds that loop. Every corner is convex or
tangent, so the inward 3 mm offset is the plain mitred offset. The wall area is the
loop area minus that offset's area.

| Check | Result |
| --- | --- |
| Loop closes; area | 1893.03484745 mm² |
| Inward 3 mm offset valid; wall area | 1074.01626013 mm² |
| Volume | oracle 2.14803252025e-5 m³, engine 2.14803252025e-5 m³ (checked to 1e-9 relative) |
| Sections at z = −9.5, 0, 6 mm | equal to the wall area (1e-9 relative) |
| Bounds | x ±48, y −18 to √308, z ±10 |
| Wall probes 1.5 mm inside each face | in the bridge, hook, slot sides; empty in the gaps, bore, slot and middle |

One probe in the first draft of the test was wrong: it was placed on the slot wall's
inner face (x = 37) instead of 1.5 mm inside it. It was corrected to x = 35.5.

Verification: `cm5.course_t5` passes. `CourseT5.hpp` is used only by this test, and no
production source changed, so the full suite result above still applies. The pinned
format, coverage, source, specs and `git diff --check` were re-run.

## T5 Tutorial 2, T6 Tutorials 1 and 2 (6 December 2026)

Branch `review/cm5-e1-course-t6-20261206`, stacked on `f66bd30`. No engine change.

### T5 Tutorial 2: 270° revolve (`cm5.course_t5`)

The section is an 18-corner stepped polygon (`course_t5::tutorial2()`), built from
Figures 5-40 to 5-44. It is revolved 270° about the horizontal centreline, which is a
construction line.

| Check | Result |
| --- | --- |
| Section area | 3100 mm², equal to the course's printed section properties |
| Centroid | (−54.84, 35.65) to 0.005 mm, equal to the printed properties |
| Volume | Pappus 5.20718982333e-4 m³, engine 5.20718982333e-4 m³ (1e-9 relative) |
| Bounds | x −120 to 45; y and z ±85 |
| Planes x = −100, −50, 20 | 3239.76742401, 2827.43338823, 1943.86045441 mm²: 270° annular sectors between the section's radii; engine equal (1e-9 relative) |

### T6 Tutorial 1, features 1–4 (`cm5.course_t6`)

All four sketches are on the Right Plane (pages 5–12, Figures 6-5 to 6-13). The third
and fourth features select different regions of one sketch.

| Feature | Profile | Extent | Closed-form area |
| --- | --- | --- | --- |
| 1 | ring between R28 and R16 | Mid Plane 70 | π(28² − 16²) |
| 2 | converted R28 arc closed by lines 50 apart up to y = 40 | Mid Plane 62 | 50·40 − (25√159 + 28²·asin(25/28)) |
| 3 | bottom contour of the shared sketch: a selected region whose loop uses the lower half of the R25 circle reversed | Mid Plane 18 | 50·70 − π·25²/2 = 2518.25229575 mm² |
| 4 | ring between R25 and R12.5 of the same sketch | Blind 12 and Blind 34 | π(25² − 12.5²) = 1472.62155637 mm² |

| Check | Result |
| --- | --- |
| Selected areas (features 3 and 4) | equal to the closed forms (1e-9 relative) |
| Volume after each feature | 1.16113264477e-4, 1.66922278458e-4, 2.12250819781e-4, 2.79991411374e-4 m³; engine equal (1e-9 relative) |
| Bodies | one after every feature |
| Sketch reuse | features 3 and 4 name the same sketch; it is not consumed |
| Bounds | x ±35, y −28 to 135, z ±28 |

### T6 Tutorial 2, features 1–2: open-profile cut sides (`cm5.course_t6`)

Pages 26–28, Figures 6-29 to 6-32:

- **Base:** a Front Plane section, 60 wide at the bottom, 45° up 10 mm to a 40-wide
  upright 50 high. Mid Plane 100. Volume 250000 mm³.
- **Cut:** on the right face (x = +20), one line from 30 below the top at the face's
  end to 30 along the top edge. Through All into the part.

The test places the cut sketch on the face's plane directly. Choosing that face in
the user interface is the native replay (e.2).

| Case | Result |
| --- | --- |
| Default side | 232000 mm³ kept; the 30×30 corner across the 40 mm upright (18000 mm³) is removed |
| Flipped, Through All in one direction | refused with `InvalidGeometry` |
| Flipped, Through All in both directions | 18000 mm³ kept: the corner prism alone |
| Default side, both directions | 232000 mm³ kept; the two sides sum to the base volume |

The flipped one-direction cut is refused correctly:

- The cut starts at the sketch plane and goes into the part.
- The flange strip in front of that plane (a 10×10/2 triangle, 100 long) is never
  inside the cut.
- The flip would leave that strip and the corner prism as two bodies, and a cut must
  leave one connected body.

### No dimensioned course example

The coverage register maps three CM5 variants to course pages that give no geometry.
They have no actual-course fixture:

- **Open thin extrude (CM-142) and thin revolve (CM-143):** T5 describes the options in
  text only (page 40). Its tutorials use a closed thin loop and a solid revolve.
- **Standalone draft (CM-148):** T8 mentions draft only in its page-2 overview. Its
  tutorials are sweep, loft and shell.

They stay covered by the analytical engine fixtures in `cm5.profiles` and
`cm5.features`. That coverage is not course acceptance.

### Verification

`cm5.course_t5` and `cm5.course_t6` pass. `CMakeLists.txt` adds only the
`cm5.course_t6` test target, and no production source changed.

- Full suite (`ctest --preset macos-debug -j2`, `ctest-run3-t5-t6.txt`): 131 of 131
  enabled tests passed. `harness.deliberate_failure` is Disabled by design. Total
  601.40 s.
- Clang analyzer on `course_t5.cpp` and `course_t6.cpp`: exit 0, no warnings
  (`static-analysis-t5-t6.txt`).
- Pinned format, `check_core_modeling.py` (257 rows, deferred gates preserved),
  `check_source.py`, `check_isolation.py`, `check_specs.py` and `git diff --check`:
  Pass.

Not run: native course replay (CM5.e.2), Windows, Linux, the physical 8 GB baseline,
and the deferred gates 6.1b, 6.4c and 7.4c. Results are in
`artifacts/core-modeling/cm5-e-course-20261206/cm5-course-t5-t6.txt`. Hashes of the
verified sources are in `source-sha256-t5-t6.txt` there.

## Generated examples for the three variants without a course example (6 December 2026)

Branch `review/cm5-e1-generated-20261206`, stacked on `9734b52`. Test
`cm5.course_generated` (`tests/core_modeling/course_generated.cpp`).

These examples are **generated, not course models**. Each reuses a course outline so
the geometry is course-like. They do not count as course acceptance.

| Variant | Generated example |
| --- | --- |
| Open thin extrude (CM-142) | The T6 Tutorial 2 base outline without its 60 mm bottom line, as a five-segment open chain on the Front Plane, Mid Plane 100 |
| Thin revolve (CM-143) | The upper stepped edge of the T5 Tutorial 2 section, a seven-segment open chain, revolved about the horizontal centreline |
| Standalone draft (CM-148) | The T6 Tutorial 2 base, both end faces (z = ±50) drafted 5° about the Top Plane, pull +Y |

**Oracle.** For the thin cases the test builds the band between the chain and its
one-sided mitred offsets as an exact polygon, with sharp corners and square end caps.
Shoelace gives the area; the first moment gives Pappus volumes. The open thin
extrude's one-sided areas are also checked against a second closed form,
L·d − d²·Σ tan(turn/2).

The draft volume is the integral of the section width times the drafted length,
250000 ∓ tan 5° · (14000/3 + 140000) mm³.

### Engine defect found and fixed

**OneDirection open thin with the default side failed on every open chain of more
than one segment**, with `InvalidGeometry` ("Selected boundary has invalid topology").
The existing engine fixtures only used a single line.

- **Cause.** `thinSection()` in `src/geometry/occt/ModelingProfiles.cpp` closed the
  band by adding the second side as one reversed wire. Its edges were added in stored
  order. When that side was the unchanged sketch wire (zero thickness on that side),
  the edges did not connect to the end cap, so the band face lost its sketch-side
  boundary.
- **Why only that case.** The reversed side, Midplane and TwoDirection all have offset
  wires on both sides, and those connected.
- **Fix.** Every edge is now added in travel order, and the second side's edges are
  reversed one by one.
- **Red check.** With `ModelingProfiles.cpp` restored to `9734b52`, `cm5.course_generated`
  fails with that error (`red-check-generated.txt`). With the fix, it passes.

### Results (engine equal to the oracle to 1e-9 relative; observed agreement to 12 digits)

| Case | Oracle | Engine |
| --- | --- | --- |
| Open thin, Midplane 2 | band 336.568542495 mm² (= L·t, L = 168.284271247 mm); volume 33656.8542495 mm³ | equal; section at z = 0 equal |
| Open thin, OneDirection 2 (outside) | 341.254833996 mm²; top at y = 62 | equal |
| Open thin, OneDirection 2 reversed (inside) | 331.882250994 mm²; top at y = 60 | equal |
| Open thin, TwoDirection 1.5 / 0.5 | 338.911688245 mm²; top at y = 61.5 | equal |
| Thin revolve, Midplane 2, 360° | band 420 mm²; Pappus 163519.897619 mm³ | equal |
| Thin revolve, OneDirection 1.5, 270° | 90628.0758221 mm³ | equal |
| Thin revolve, OneDirection 1.5 reversed, 270° | 93331.8089996 mm³ | equal |
| Thin revolve sections at x = −100 | 270° or 360° annular sectors of the band's radii | equal |
| Draft 5° inward | 237343.306677 mm³; section at y = 30: 3790.02720754 mm²; z reach ±50 | equal |
| Draft 5° outward | 262656.693323 mm³; section at y = 30: 4209.97279246 mm²; z reach ±(50 + 60 tan 5°) | equal |

Before the fix, the default-side thin revolve (OneDirection 1.5, 270°) also failed with
that error. The probe stopped there, so the reversed case was not observed before the fix.

### Verification

- Full suite (`ctest --preset macos-debug -j2`): 132 of 132 enabled tests passed.
  `harness.deliberate_failure` is Disabled by design. Total 674.73 s.
- Clang analyzer on `ModelingProfiles.cpp` and `course_generated.cpp`: exit 0, no
  warnings.
- Pinned format, `check_core_modeling.py`, `check_source.py`, `check_isolation.py`,
  `check_specs.py` and `git diff --check`: Pass.

Not run: native replay (CM5.e.2), Windows, Linux, the physical 8 GB baseline, and the
deferred gates 6.1b, 6.4c and 7.4c.

Artifacts in `artifacts/core-modeling/cm5-e-course-20261206/`:
`cm5-course-generated.txt`, `red-check-generated.txt`, `static-analysis-generated.txt`,
`ctest-run4-generated.txt` and `source-sha256-generated.txt`.
