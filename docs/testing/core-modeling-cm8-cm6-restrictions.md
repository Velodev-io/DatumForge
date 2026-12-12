# CM8-6-A — loft and sweep restrictions, exact full round and face fillet, Instances to Skip: verification

12 December 2026. Branch `review/cm8-cm6-restrictions-20261212`, from `main` at `33bf1c8`
(after pull request #23 merged).
Decision: [core-modeling-cm8-cm6-restrictions.md](../decisions/core-modeling-cm8-cm6-restrictions.md).
Artifacts: [cm8-cm6-restrictions-20261212](artifacts/core-modeling/cm8-cm6-restrictions-20261212/)
(local paths replaced by `<repo>` and `<scratch>`).

Everything below ran on the available Mac (Apple silicon, macOS 27.2, Qt 6.10.0, OCCT 7.9,
debug build `build/macos-debug`). Windows, Linux, device and 8 GB resource checks were
**not run**. Those gates stay Blocked, and so do the deferred gates 6.1b/6.4c/7.4c.

## Outcome per restriction

| Restriction | Outcome |
| --- | --- |
| Sweep with more than one guide (CM-215) | Implemented. Two guides: similarity map; three: affine; more: least-squares affine with a residual check (non-affine sets refused). Stations refined 16 to 128 until every guide lies on the result within 1e-3 mm, else refused with the measured deviation |
| Loft with more than one guide (CM-219) | Implemented in the new skinner; guides lie on the result within 1e-8 m. Centerline lofts keep one guide |
| Loft start/end tangency (CM-216) | Normal to profile and Direction vector, each with Reverse and a tangent length 0.01–100. Tangent to face stays `UnsupportedOperation` (no tangent field along a whole section in the interpolation) |
| Several loft connectors (CM-225) | Implemented: sections split at every connector fraction and matched span by span |
| Loft sections with holes (CM-222) | Implemented: outer and hole loops lofted separately, outer lofts fused and hole lofts cut; unequal hole counts refused; several regions give several bodies |
| Full round (CM-184) | Exact constructive round promoted for prismatic ribs (planar faces, parallel straight center edges, planar ends square to them). Curved centers, varying width, face chains and drafted ends stay R1 |
| Face fillet (CM-183) | Promoted for adjacent face sets (the exact fillet of their common edges). Sets with no common edge stay R1 |
| Face fillet with hold line (CM-268) | Blocked (R1): OCCT 7.9 edge fillets take no hold-line boundary |
| Feature-pattern Instances to Skip (CM-265) | Implemented: engine, contract, store (rank 26), PropertyManager list and graphics-area picks |

Schema: one new manifest, `;cm8-cm6-options=1`, reader rank 26, required only by loft
tangent lengths or direction vectors and by pattern skip lists. Stored provenance records
are unchanged (the instance annotation on the topology is display-only).

## Module-0 blend experiment

`cm6.blend_experiment` ([output](artifacts/core-modeling/cm8-cm6-restrictions-20261212/blend-experiment.txt)):

| Probe | Result |
| --- | --- |
| OCCT edge fillet at the exact half width | Not exact: refused at R and R(1 − 1e-12), built at R(1 − 1e-9) and R(1 − 1e-7) with a sliver of the center face left |
| Constructive full round: box, parallel rib, drafted rib (R 5.456543 mm), asymmetric rib (R 5.349634 mm), rib into a wall | Pass, volume error at most 1.46e-11 mm³ against the analytic area, center face consumed, BRepCheck valid |
| Face fillet of adjacent sets | Pass, exact volume |
| Tapered-in-plan rib, curved center face, non-adjacent face sets, hold line | Blocked as recorded (R1) |

## Results

| Check | Result |
| --- | --- |
| `cm8.cm6_restrictions` | Pass: loft end conditions against a Hermite oracle within 1e-6 relative, axial alignment, tangent length, a 45° direction vector, an in-plane direction refused and Tangent to face refused; one, two and three connectors; annulus loft against the frustum difference, two regions as two bodies, unequal holes refused; two bulging loft guides on the result within 1e-8 m; sweeps with two straight guides (46666.67 mm³), three guides (38333.33 mm³) and curved guides within 1e-6 m, four non-affine guides refused; parallel and drafted full rounds against the analytic volume within 1e-12 m³ with the center face consumed, drafted ends refused; adjacent face fillet exact, a disjoint pair refused; T7 Tutorial 1 4 × 2 hole pattern 8 → 6 → 7 holes, a circular pattern 6 → 4, seven invalid skip lists refused, and every face of a kept instance naming its instance |
| `cm8.cm6_store` | Pass: no new manifest without the new keys; `;hole-catalog-v2=1;cm8-cm6-options=1` after a skip list and a tangent length; both survive save and reopen; a forged manifest refused (`IncompatibleSchema`); the legacy project keeps its manifest |
| `cm6.blend_experiment` | Pass (0 failing promotable probes); see above |
| `cm8.cm6_native` | Offscreen in ctest: pass; Cocoa: see below |
| Updated existing tests | `cm8.features` (Normal to profile now builds), `cm6.workflow_contracts` and `cm6.features` (fake face tokens now `ReferenceMissing`, a face in both sets `InvalidInput`) |
| Full `ctest --preset macos-debug -j2` | 163 of 163 enabled tests pass in 812 s; `harness.deliberate_failure` is disabled by design ([ctest-full.txt](artifacts/core-modeling/cm8-cm6-restrictions-20261212/ctest-full.txt)) |
| Production falsification | 12 mutations, each restored from git; all 12 caught; the production diff after restore is empty ([falsification.txt](artifacts/core-modeling/cm8-cm6-restrictions-20261212/falsification.txt), [script](artifacts/core-modeling/cm8-cm6-restrictions-20261212/falsify.py.txt)). Engine: tangent length ignored, loft guides ignored, sweep stations not refined, full-round radius off by 0.1 %, disjoint face sets admitted, skip ignored, no rank 26, no instance on the topology. PropertyManager: no skip stored, face set 1 filled from set 2, a graphics pick naming no loft direction, a graphics pick ignoring empty face sets |
| Clang static analyzer | No findings on the 17 changed `.cpp` files ([static-analysis.txt](artifacts/core-modeling/cm8-cm6-restrictions-20261212/static-analysis.txt)) |
| Checks | `format_sources` (pinned clang-format 21.1.8), `check_source`, `check_isolation`, `check_architecture`, `check_core_modeling` and `check_specs` pass ([checks.txt](artifacts/core-modeling/cm8-cm6-restrictions-20261212/checks.txt)) |
| Hosted CI | Pull request #24, run 48983155350 on `2b897f5`: success. Select systems, Windows x86_64 (29 min), macOS arm64 (33 min) and Linux x86_64 (35 min) all pass. The first run (48982183174, on `1425c8d`) failed on Windows only: MSVC refused a `Sweep.cpp` parameter named `near`, a Windows macro; it was renamed. Hosted runners are not the physical Windows, Linux or 8 GB gates |

## Native verification

`cm8_cm6_native` at Cocoa 100, 125, 150, 175 and 200 % (`CAD_NATIVE_TEST=1`, synthetic Qt
input), 6 of 6 at every scale ([summary](artifacts/core-modeling/cm8-cm6-restrictions-20261212/native-summary.txt),
[script](artifacts/core-modeling/cm8-cm6-restrictions-20261212/native-run.sh.txt), logs
`cm8_cm6_native-native-*.txt`). Every pick is a mouse click in the 3D view on the displayed
model, checked first with the viewport's own pick:

- `fullRound`: drafted rib (13.5 mm foot, 10 mm top, 20 mm high, 80 mm) on a plate; side face,
  center face and side face clicked into the three sets; volume equals the rib minus the two
  corner regions within 1e-12 m³; undo restores it.
- `faceFillet`: rib side face and plate top face clicked into face sets 1 and 2, radius 2 mm;
  volume adds 80 mm × the concave corner area within 1e-12 m³.
- `loftDirection`: loft between two circles, Direction vector start constraint along a block
  edge clicked in the 3D view, tangent length 2; the stored intent names the edge and the
  measured volume is the worker's exact loft for that intent, different from the frustum.
- `patternSkip`: 3 × 2 boss pattern; a click on the top face of instance (2, 2) checks it in
  Instances to skip; one boss less after Accept; the stored list is shown on edit and kept
  when the count changes; save and reopen keep the intents and the volume.

Offscreen (`ctest`), the 3D view has no graphics, so the same test sets the workspace
selection the click would make; the PropertyManager behaviour is the same.

A skipped instance has no geometry to click, so it is resumed from the list, not in the
graphics area.

## Not run

Windows, Linux, device, installed-release and 8 GB resource checks. They stay Blocked, as do
6.1b/6.4c/7.4c. No course-wide acceptance is claimed: the T7 Tutorial 1 hole pattern
(8 → 6 → 7 holes) is the only course example with dimensions used here.

## Register and task status

The helper that updated the register is in the artifacts
([register-cm8-6a.py.txt](artifacts/core-modeling/cm8-cm6-restrictions-20261212/register-cm8-6a.py.txt)). Rows CM-183, CM-184, CM-215, CM-216,
CM-219, CM-222, CM-225, CM-265 and CM-268 gain the CM8-6-A evidence and a `cm8_6a` record.
CM-183 and CM-184 move from Blocked to In progress for their supported subsets; CM-268 stays
Blocked (R1). No row is closed for full acceptance. `task-status.json` notes the change under
CM6.b and CM8.b.
