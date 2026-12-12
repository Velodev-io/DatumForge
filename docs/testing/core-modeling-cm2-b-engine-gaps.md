# CM2-B — Engine gaps: verification

11–12 December 2026. Branch `review/cm2-b-engine-gaps-20261212`, from `main` at `cd00d96`.
Decision: [core-modeling-cm2-engine-gaps.md](../decisions/core-modeling-cm2-engine-gaps.md).
Artifacts: [cm2-b-engine-gaps-20261212](artifacts/core-modeling/cm2-b-engine-gaps-20261212/)
(local paths replaced by `<repo>`, `<scratch>`, `<temp>` and `<home>`).

Everything below ran on the available Mac (Apple silicon, macOS 27.2, Qt 6.10.0, debug
build `build/macos-debug`). Windows, Linux, device and 8 GB resource checks were **not
run**. Those gates stay Blocked, and so do the deferred gates 6.1b/6.4c/7.4c.

## Outcome per item

| Item | Outcome |
| --- | --- |
| 1. Instances to Skip (linear and circular sketch patterns) | Done. Engine, request contract, stored definition and PropertyManager: a list of instances (uncheck to skip, check to resume) and a click on a previewed instance on the canvas |
| 2. Fillet Keep constrained corners | Done for line/line corners: the corner stays as a construction virtual sharp held by an `Intersection` relation, so relations and dimensions to it survive and still drive it. Refused with a reason for an arc operand (the solver refuses a point-on-arc relation off the trim) |
| 3. Editing an applied sketch pattern | Done. Pattern records store their definition. Edit Sketch Pattern reopens it with its parameters filled in. Instances that survive keep their identities, and removed instances go through constraint disclosure. New store manifest `;sketch-pattern-definitions=1`, reader rank 24; older readers refuse |
| 4. Offset Entities on projected edges and faces | Done for converted members and a face's outer loop: convert with Convert Entities, then offset as one chain (chains picked in any order are now ordered). Offset on Surface is a 3D tool outside T3 p. 32 and is not implemented. A face picked directly in Offset Entities is not offered (two steps instead of one) |
| 5. Native cases | Done: several corners with one radius (Equal arcs), line/arc, arc/arc and spline/line fillets; a chamfer that removes a relation, listed and confirmed by the user (CM-057) |
| 6. Dedicated icons | Done: the eleven CM2 commands and Edit Sketch Pattern, each a distinct glyph in `CommandIcons.hpp` ([icon sheet](artifacts/core-modeling/cm2-b-engine-gaps-20261212/screenshots/200-cm2-command-icons.png)) |

## What changed

| File | Change |
| --- | --- |
| `src/sketch/LineEditing.cpp` | Pattern layout/instance helpers; `skip`; stored `definition`; new `Edit pattern` request mode; `keep_corner` for Sketch Fillet; several corner points filleted with one radius (`previewFilletCorners`); offset chains walked into connected order |
| `src/sketch/EditHistory.cpp` | Strict validation of the optional pattern `definition` |
| `src/persistence/ProjectStore.cpp` | `cm19Manifest` = `…;sketch-pattern-definitions=1`, rank 24, in every manifest list, the apply chain, import and migration; `sketchRequirement` returns 24 for an edit record with a definition |
| `apps/desktop/SketchEditingUI.cpp`, `SketchPanel.hpp`, `SketchPanel.cpp` | Instances list, canvas skip, Edit Sketch Pattern, Keep constrained corners check box; no drag or relation pop-up while a sketch-edit preview is pending |
| `apps/desktop/WorkspaceChrome.cpp`, `MenuBar.cpp` | `sketch.op.EditPattern` in the pattern flyout and Tools > Sketch Tools, enabled for one selected pattern seed or instance |
| `apps/desktop/CommandIcons.hpp` | Twelve `sketch.op.*` glyphs |
| `tests/core_modeling/engine_gaps.cpp`, `engine_gaps_native.cpp`, `CMakeLists.txt` | `cm2.engine_gaps`, `cm2.engine_gaps_native` |

There are no worker or wire changes. `PreviewSketchEdit` carries the new request fields
and the reply keys are unchanged. The UI holds no exact geometry: candidates come from the
worker and are displayed as received.

## Store and unit test: `cm2.engine_gaps`

| Function | Covers |
| --- | --- |
| `instancesToSkip` | Linear 3 × 2 with skips {4, 1} keeps indices 2, 3 and 5 at exact positions; circular 6 with 3 skipped; refusals: the seed, out of range, duplicates, a non-integer, skipping every instance, a non-list |
| `editPattern` | Reopen with count 3→4 and spacing 10→15 mm: no disclosure, same record id, instance 2 keeps its id and its Vertical and Length relations; skipping 2 removes it and its orphan points and discloses both relations; restoring regenerates it; the pattern follows a moved seed; a circular edit keeps its center; refusals: unknown record, record without definition, unknown key, a later edit that used an instance, a deleted seed |
| `definitionValidation` | `Sketch::parse` refuses definition version 2, an extra key, a foreign parameter, a missing parameter, the seed or an out-of-range index skipped, a member that is not a descendant, a missing instance, a definition on a Mirror record, a non-map definition |
| `keepConstrainedCorners` | Without the option the corner's Distance is disclosed; with it nothing is, the corner is construction, the Distance and an `Intersection(corner, h, v)` remain, and changing the Distance to 40 mm moves the solved corner; crossing lines get a new construction sharp; a line/arc corner and a non-boolean option are refused |
| `sharedRadiusCorners` | Three corners of a rectangle with one radius: three R4 arcs, three records, two Equal relations; a Radius on the first arc drives all three; duplicate corners refused |
| `offsetChainOrder` | A closed four-line chain given out of order offsets like the ordered chain; a chain with a gap is refused |
| `storeContract` | Without patterns the manifest stays without the new token; a pattern with a definition writes `…;conversion-v5=1;sketch-pattern-definitions=1`; save, close and reopen round-trip exactly; Edit pattern after reopening; undo keeps the newer manifest; a copy with the token stripped (rank 23) is refused on open; the legacy file still opens |

## Native test: `cm2.engine_gaps_native`

Nothing is seeded. Every sketch is drawn with canvas clicks with Grid snap on. Geometry is
selected on the canvas (a plain click on empty space clears, Ctrl/Cmd-click adds), and
commands start from the Sketch tab, its flyouts or Tools > Sketch Tools.

| Case | Covers |
| --- | --- |
| `iconsAndOptions` | Twelve icons, each with ink and each distinct; Edit Sketch Pattern disabled with no pattern selected; Keep constrained corners shown for Fillet only; the instance list shown for patterns only, labelled (i, j) and k, with five entries for 3 × 2 and for 6 |
| `linearSkipAndEdit` | Linear pattern of a circle, 4 at 10 mm; a plain click on the previewed third instance skips it and previews again (its list entry unchecked); the list unchecks and resumes another; Apply. Edit Sketch Pattern from an instance: title, locked method, hidden seed rows, count 4, spacing 10, index 2 unchecked; count 5, spacing 12; Apply; circles exactly at 0, 12, 36 and 48 mm, none at 24; one pattern record, skip {2} |
| `circularSkip` | Circular pattern of a line, 4 about (50, 0), instance 3 unchecked: three lines, exact, skip {2} |
| `chamferDisclosure` (CM-057) | A Horizontal line chamfered 5 mm: the PropertyManager lists "Horizontal · Line n", Apply stays disabled, the consent box is clicked, Apply; the chamfer line (35, 0)–(40, 5) and no Horizontal relation remain |
| `keepConstrainedCorner` | A Fixed corner point: without the option the preview lists the Fixed relation; with it, nothing is listed and Apply is enabled at once; the corner is a construction point at (100, 0) with its Fixed and an Intersection relation; trimmed lines exact |
| `filletCases` | Two corners of a drawn rectangle with one radius (two R4 arcs, Equal); line/arc, arc/arc (two 3 point arcs) and spline/line (on their shared corner) fillets, each R2; five Fillet records |
| `offsetConverted` | A 40 × 30 × 10 mm box; Reference Geometry > Edit supports converts its top face (Face source, the Plane candidate at z = 10 mm) into a new sketch; Edit Sketch; the four converted lines picked on the canvas offset 5 mm as one chain; one converted edge offset 3 mm reversed; nine lines, the offset loop exact, the converted members unchanged |
| `saveReopenAndEditAgain` | All sketches save and reopen with identical encodings; Edit Sketch on the pattern sketch, Edit Sketch Pattern from an instance shows count 5 and spacing 12 from the reopened definition; count 3; two circles remain |

## Results

| Check | Result |
| --- | --- |
| `cm2.engine_gaps` | Pass |
| `cm2.engine_gaps_native` offscreen | 10 of 10 pass |
| `cm2.engine_gaps_native` Cocoa 100, 125, 150, 175 and 200 % ([script](artifacts/core-modeling/cm2-b-engine-gaps-20261212/native-run.sh.txt), [summary](artifacts/core-modeling/cm2-b-engine-gaps-20261212/native-summary.txt), logs per scale) | 10 of 10 pass at each scale, exit 0; the expected device pixel ratio is checked at start. Screenshots at 100 and 200 % in [screenshots](artifacts/core-modeling/cm2-b-engine-gaps-20261212/screenshots/) |
| Affected suites before the full run (`cm2.*`, `module3.*`, `module6.persistence`) | 18 of 18 pass |
| Full `ctest --preset macos-debug -j2` | 153 of 153 enabled tests pass in 883 s; `harness.deliberate_failure` is disabled by design ([log](artifacts/core-modeling/cm2-b-engine-gaps-20261212/ctest-full.txt)) |
| Falsification ([log](artifacts/core-modeling/cm2-b-engine-gaps-20261212/falsification.txt)) | Six production mutations, each restored afterwards (no production diff remains): canvas instance click ignored (2 native cases fail); skip never sent (3 fail); kept corner still disclosed (unit and 1 native fail); surviving instances regenerated instead of moved (unit fails); pattern definitions not ranked 24 (unit store contract fails); offset chain not ordered (unit and 1 native fail) |
| Clang static analyzer on the nine changed `.cpp` files ([log](artifacts/core-modeling/cm2-b-engine-gaps-20261212/static-analysis.txt)) | No findings |
| `tools/format_sources.py` (pinned clang-format 21.1.8), `check_source.py`, `check_isolation.py` | Pass |
| `tools/check_architecture.py build/macos-debug` | Pass: UI has no exact-kernel/database/test dependency; the worker owns OCCT |
| `tools/check_core_modeling.py` | Pass: 272 rows, deferred gates preserved |
| `docs/scripts/check_specs.py` | Pass, no errors |

Problems found on the way and fixed: an `Intersection` relation added before the
disclosure step was itself removed (now added after); a point-on-arc relation for a kept
arc corner is refused by the solver, so the option is limited to two lines; the converted
face loop was refused because the PropertyManager lists picks in sketch order (chains are
now ordered); a canvas click on a previewed instance would have started a draft drag (no
drag or relation pop-up while a preview is pending). A first full ctest run was discarded
because the Mac slept during it; its timings were wall-clock hours.

## Register

The register rows record the new native evidence, `native_case` and this record. No row's
status changes; every CM2 row stays In progress.

- **Now pass natively at five scales:** CM-048 (shared radius), CM-051 (arc/arc), CM-052
  (line/arc), CM-057 (constraint-loss disclosure) and CM-069 (editable pattern). CM-050
  also records Keep constrained corners. CM-066 and CM-067 record Instances to Skip.
- **Partial:**
  - CM-053: spline/line only; spline/spline and spline/arc have no native case.
  - CM-065: converted face loop and edge; a face must be converted first; Offset on Surface
    is out of scope.
  - CM-265: the sketch-pattern case is implemented; the feature-pattern cases (T7 p. 19)
    are not.
- CM2.a–e in `task-status.json` stay In progress.

## Left for CM2-C

- Course-corpus replay of the T3 editing exercises.
- Per-variant acceptance for every CM2 row, in the CM1-D style (`variant_evidence`,
  `acceptance_outcome` and checker rules).
- Native spline/spline and spline/arc fillets.
- Offset Entities taking a model face directly.
- Feature-pattern Instances to Skip is CM6 work (CM-265).
- Windows, Linux, device and resource (8 GB) runs.

## Hosted CI

Pull request #20, run 48943947152 on 26d029e: **success** on the first attempt.

| Job | Result |
| --- | --- |
| Select systems | Pass |
| Linux x86_64 (headless) | Pass, 22 min |
| Windows x86_64 (headless) | Pass, 45 min |
| macOS arm64 | Pass, 32 min |

Hosted CI runs headless. It does not stand in for the Windows or Linux native sessions,
which were not run.
