# CM5.e.1 — T5 course fixtures on the actual course profiles

Date: 6 December 2026. Branch: `review/cm5-e-course-20261205`, stacked on `a8de882`.
Platform: the available Mac only (Apple Silicon, macOS 27.2.1, Qt 6.10, OCCT 7.9).
Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c and 7.4c
remain Blocked and were not run.

## Status

| Layer | Status |
| --- | --- |
| Experiment | None. The kernel-free oracle is a test fixture, not a product path. |
| Production implementation | Done: the swept-draft fallback for Blind, Midplane and ThroughAll ([decision](../decisions/core-modeling-cm5-drafted-sections.md)). |
| Engine verification | Pass: `cm5.course_t5` against the kernel-free oracle (below). |
| Native verification | Not run for the course profile. Native course replay is CM5.e.2. |
| Full acceptance | Blocked: the remaining e.1 course fixtures, e.2, e.5, and the platform, device and resource gates. |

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
