# DatumForge — Project Status

Living checklist maintained across sessions.
Format: `[ ]` not started, `[/]` in progress, `[x]` done, `[~]` deferred/blocked.

`[x]` means implemented and verified on the available Mac development build. It
does not mean full acceptance. Linux and Windows have only been built and tested
headless on hosted CI runners, never in a real desktop session, and the
[coverage register](docs/research/core-modeling-coverage.json) has no row closed
for full course acceptance (272 rows: 246 In progress, 26 Blocked).

Last Updated: 2026-12-09

---

## Summary

- **Platform:** Modules 0–12 are implemented and verified on the available Mac, a
  physical 8 GB Apple M2. Linux x86_64 and Windows x86_64 build and pass the test
  suite headless on hosted CI runners. Everything that needs a real Linux or Windows
  machine is still Blocked.
- **Last full test run (8 December 2026):** all 135 enabled CTests passed on the
  `macos-debug` build of the source now on `main` (1,166 seconds). The intentional
  `harness.deliberate_failure` test stays disabled (136 registered).
  With the CM5.e.3 work, which adds one test, 136 of 136 enabled tests passed the
  same day (702 seconds).
  On 9 December 2026, on the open CM5.e branch that adds `cm5.drawn_courses`, 137 of
  137 enabled tests passed (653 seconds). On the branch stacked on it, which adds
  `cm5.course_rows`, 138 of 138 enabled tests passed the same day (724 seconds).
  On the CM1 model-edge operand branch, which adds two tests, 138 of 140 enabled
  tests passed (728 seconds); the two failures were a stale assertion of the old
  read-only rule and the register check for an evidence document not yet written.
  Both pass after the fix; the full suite was not rerun.
  On the upstream-follow branch, which adds `cm5.topology_follow`, 141 of 141 enabled
  tests passed (767 seconds), and `cm5_course_rows`, `cm5_workflow_contracts` and
  `cm6_workflow_contracts` passed natively at five Cocoa scales.
- **Hosted CI (8 December 2026):** on one commit, Linux (GCC 13.3), Windows
  (MSVC 19.52) and macOS arm64 (AppleClang 21) each passed 134 of 134 tests, run
  headless with no OpenGL and without the hardware-only benchmark. See
  [what a green run does and does not show](docs/testing/hosted-ci.md).
  The CM5.e.3 pull request (#7) passed 135 of 135 on each of the three systems the
  same day, also headless. Pull request #8 (both CM5.e branches) passed 137 of 137 on
  each system on 9 December 2026, after the save and reopen waits of
  `cm5.drawn_courses` were raised to 60 s.
- **Branches:** Pull request #2 merged `review/sketch-line-chain-20261208` on
  8 December 2026, which brought in all work from CM7 through the sketch line-chain
  fix. Pull requests #4 (hosted CI and the Windows fixes), #5 (these status
  documents) and #6 (MCP source formatting) merged the same day. `main` is now the
  only branch: every review and feature branch was deleted that day after checking
  that its work was already on `main`. Branch names quoted further down this file
  are historical. Pull request #7 then carried
  `review/cm5-e3-course-mutations-20261208` (CM5.e.3) to `main`, after its hosted CI
  run passed. Pull request #8 carried both CM5.e branches
  (`review/cm5-e-native-course-sketches-20261209` and
  `review/cm5-e-coverage-rows-20261209`) to `main` at `6af1a9e` on 9 December 2026,
  after its hosted CI run passed. Pull request #9 carried
  `review/cm1-model-edge-operands-20261209` (CM1 relations to projected model edges and
  vertices) to `main` at `73487c2` on 9 December 2026. Pull requests #11 and #12 carried
  `review/cm1-analytic-conversion-20261210`, which keeps converted circles and arcs
  circular, and `review/cm1-conic-conversion-20261210`, which keeps other converted
  circles and ellipses elliptical and lets a spline be tangent to fixed geometry, on
  10 December 2026. Pull request #10 carried `review/cm5-upstream-follow-20261209`, the
  repair that lets references follow upstream edits, on 11 December 2026.
  Pull request #13 carried `review/cm1-native-spline-operands-20261210`, the native
  spline test, to `main` at `5d55a23`, and pull request #14 carried
  `review/cm0-a-register-reconciliation-20261211`, which reconciles the coverage register
  and adds the 15 decided rows, at `bb7d6f3`; both on 11 December 2026, after their
  hosted CI runs passed.
- **Open work, in order:**
  1. The whole-milestone gaps listed under CM0–CM3 and CM9 below. CM1's projected
     straight-edge, vertex, circular-edge, ellipse and spline operands are done on
     the available Mac, natively too.
  2. Smart Dimension Tasks C–G.
  3. Blocked gates that need hardware or credentials: real Windows and Linux
     machines, macOS x86_64, assistive technology, Apple notarization, and
     6.1b/6.4c/7.4c.

The 5 December 2026 completion request and its four stages are recorded in
[task.md](task.md).

---

## 1. Core Modules (M0–M12, available Mac)

- [x] **Module 0: Step Zero & Feasibility** — Research baseline, toolchains, isolated feasibility experiments.
- [x] **Module 1: Architecture & IPC** — Native desktop shell (Qt 6) + dedicated CAD worker process (OCCT/PlaneGCS) over local IPC.
- [x] **Module 2: Document Model & Persistence** — SQLite document store, atomic commits, revisions, undo/redo, crash recovery.
- [x] **Module 3: 2D Sketching & Constraint Solving** — Planar sketches, PlaneGCS geometric constraints, equations, direct-editing repair.
- [x] **Module 4: Modeling Workspace & Solid Features**
  - [x] **Module 4.0:** Command tabs (Features/Sketch/Evaluate), left PropertyManager/Feature Tree, viewport chrome.
  - [x] **Module 4.1+:** OCCT solid features (extrude, revolve, fillets, chamfers, draft, boolean cut/join, measurement).
- [x] **Module 5: History DAG & Reference Repair** — Parameter dependency graph, upstream topology tracking, explicit reference repair.
- [x] **Module 6: Neutral CAD Exchange** — STEP, IGES, STL, OBJ export/import and portable Part copies.
- [~] **Module 6.1b / 6.4c:** Import job limits and hostile-file/disk-full exchange tests. The available-Mac parts pass; the rest is Blocked. See [section 6](#6-platform--acceptance-gates).
- [x] **Module 7: Assemblies & Mates** — Multi-part assembly hierarchy, rigid mates, transform solver, interference detection.
- [~] **Module 7.4c:** Portable assembly loading and resource measurement. The available-Mac parts pass; the full resource matrix is Blocked.
- [x] **Module 8: 2D Drawings** — Standard orthographic views, section views, detail projections, dimension display.
- [x] **Module 9: Unified Interaction & Polish** — Cross-document shortcut consistency, UI styling, high-DPI handling.
- [x] **Module 10: Hardening & Fault Tolerance** — Headless validation suite, corrupted-file recovery, IPC disconnect resilience.
- [x] **Module 11: Real 8 GB Performance & Cross-Module Acceptance** — Available-Mac physical 8 GB reference benchmarks (B0–B3) and cross-module acceptance reconciliation verified. B0 cold p95 1.58s / warm p95 0.76s, B0 idle settle 215.3 MiB steady / 228.5 MiB peak (≤350 MiB), B1 ack p95 0.24 ms / preview p95 39.0 ms / edit p95 75.4 ms / volume error 0.0, B2 save p95 1.26s / reopen p95 4.40s / 2303 FPS / 100-cycle cache plateau (0 bytes after trim), B3 coarse reopen p95 1.51s / 719.7 FPS / 167.3 MiB steady footprint. B4 translator subset, B5 drawing/PDF, B6 29/29 fault cases pass. See [Module 11 evidence](docs/testing/module-11.md). Deferred 6.1b/6.4c/7.4c remain Blocked; Windows/Linux/assistive-technology Blocked.
- [x] **Module 12: Production Packaging & Release** — Native macOS arm64 standalone distribution bundle (`DatumForge.app`, 88 MB) and disk image (`DatumForge-0.1.0-mac-arm64.dmg`) packaged from `CAD_RELEASE_PACKAGE=ON` build with 36 runtime shared libraries (Qt 6.10.0, OCCT 7.9.2, dynamic `libcad_planegcs.dylib`), ad-hoc codesigned, verified with zero test probes/overrides in clean isolated environment under macOS `sandbox-exec` network denial (offscreen + native Cocoa). AC-01–AC-07 installed smoke suite passes on shipped `cad-worker`; OD-01 resolved; installation guide and release checklist published. See [Module 12 evidence](docs/testing/module-12.md). Deferred 6.1b/6.4c/7.4c, Windows/Linux/macOS x86_64/13.0 packages, and Apple Developer ID notarization remain **Blocked**.

Thirteen TECH_SPEC acceptance tasks are still unchecked: 1.4c, 2.4b, 2.4c, 3.4c,
4.0c, 4.4c, 5.4c, 6.1b, 6.4c, 7.4c, 9.2b, 9.4a and 10.2a. Each needs platform,
device, resource or failure-injection evidence that this Mac does not provide in full.

---

## 2. Core-Modeling Expansion (CM0–CM9, T2–T8 Syllabus Alignment)

The lettered task boxes are in [docs/CORE_MODELING.md](docs/CORE_MODELING.md). Each
task's record is in [task-status.json](docs/testing/task-status.json).

- [/] **CM0: Baseline & Feasibility** — CM0.a, b, d and e pass. CM0.a passed on 11 December 2026: the register was reconciled, and on the user's decision the 15 course options with no row were added as CM-258 to CM-272 ([verification](docs/testing/core-modeling-cm0-a-reconciliation.md)); the Pass covers coverage and traceability, not implementation or acceptance of any row. CM0.c is Blocked: the full-round fillet experiment failed and general face blends are unproven.
- [/] **CM1: Sketch Primitives & Relations** — Verified slices: five rectangle methods, four slot methods, ellipse/elliptical arc/parabola/spline, broader relations and cross-sketch Pierce. Relations to projected straight model edges and vertices pass on the available Mac (9 December 2026; [verification](docs/testing/core-modeling-cm1-model-edge-operands.md)). Converted circles and arcs in parallel planes stay circular, with read-only generated dimensions, so Concentric and Coradial use projected circular edges (10 December 2026; [verification](docs/testing/core-modeling-cm1-analytic-conversion.md)). Other converted circles and ellipses stay elliptical, and spline and ellipse tangency and spline control points of projected edges pass (10 December 2026; [verification](docs/testing/core-modeling-cm1-conic-conversion.md)). The spline cases also pass natively at five Cocoa scales (10 December 2026; [verification](docs/testing/core-modeling-cm1-spline-native.md)). A drawn ellipse tangent to a projected edge, and upstream edits that converted edges follow without a repair, pass natively (11 December 2026; [verification](docs/testing/core-modeling-cm1-a-native-ellipse-upstream.md)). Relation members can be picked on the sketch canvas with Ctrl/Cmd- or Shift-click, in click order, and Convert Entities sources (model edges and vertices) in the 3D viewport; both pass natively at five Cocoa scales (11 December 2026; [decision](docs/decisions/core-modeling-cm1-picking.md), [verification](docs/testing/core-modeling-cm1-b-picking.md)). The course rows CM-258 to CM-263 pass natively at five Cocoa scales (11 December 2026; [decision](docs/decisions/core-modeling-cm1-relation-rows.md), [verification](docs/testing/core-modeling-cm1-c-relation-rows.md)): Horizontal and Vertical on one or more lines; projected edges, datum-plane and axis traces (version 5 conversions) and another sketch's line acting as lines; native Parallel, Perpendicular and Equal; Existing Relations with Delete and Delete All; Display/Delete Relations; the pop-up relation toolbar; and Perimeter Circle. Per-variant acceptance of every CM1 row is recorded (11 December 2026, CM1-D; [decision](docs/decisions/core-modeling-cm1-acceptance.md), [verification](docs/testing/core-modeling-cm1-d-acceptance.md)): 77 of 89 operand and option cases pass on the available Mac; the explicit repair after a topology change, upstream depth/Suppress/Delete, face sources and Convert Entities while sketching pass natively at five Cocoa scales. CM1.c passes on the available Mac; CM1.a, b, d and e stay open for the 12 remaining cases and silhouette edges. Full acceptance stays Blocked.
- [/] **CM2: Sketch Editing**
  - [x] Straight-line trim (to closest, inside/outside) and dynamic extend slice.
  - [/] Power trim, corner trim, sketch fillet/chamfer, offset entities, sketch transforms and patterns: engine implemented, with a [scoped repair](docs/testing/core-modeling-cm2-editing-repair.md) verified on 14 November 2026.
  - [/] Native controls for every engine operation (11 December 2026, CM2-A): Sketch tab flyouts and Tools > Sketch Tools, one PropertyManager with canvas selection in click order, worker previews, constraint disclosure, draft undo; `cm2.editing_native` passes at Cocoa 100–200 % on the available Mac ([decision](docs/decisions/core-modeling-cm2-native-controls.md), [verification](docs/testing/core-modeling-cm2-a-native-controls.md)). The engine gaps CM2-A listed are closed (11 December 2026, CM2-B): Instances to Skip for linear and circular sketch patterns (PropertyManager list or a click on a previewed instance); Edit Sketch Pattern reopens an applied pattern with its stored parameters (pattern definitions need the `;sketch-pattern-definitions=1` manifest, reader rank 24; older readers refuse); Keep constrained corners for line/line fillets; several corners filleted with one radius; offsets of converted face loops and edges; dedicated icons. `cm2.engine_gaps_native` passes at Cocoa 100–200 % on the available Mac ([decision](docs/decisions/core-modeling-cm2-engine-gaps.md), [verification](docs/testing/core-modeling-cm2-b-engine-gaps.md)). The course corpus and per-variant acceptance are done on the available Mac (12 December 2026, CM2-C).
  - [/] T3 course corpus and per-variant acceptance (12 December 2026, CM2-C). `cm2.course_t3_native` builds T3 Tutorials 1–3 natively and matches a kernel-free oracle; it passes at Cocoa 100–200 % on the available Mac. Production changes: Trim to closest on circles and arcs, whole remainders of trimmed circles and arcs, Select chain, and mirrors onto the mirror line. Every CM2 row records per-variant acceptance: 48 of 59 cases pass, and 27 of 35 rows pass every case. CM2.a and CM2.c pass on the available Mac; CM2.b, d and e stay In progress ([decision](docs/decisions/core-modeling-cm2-course-acceptance.md), [verification](docs/testing/core-modeling-cm2-c-course-acceptance.md)). Windows, Linux, device and 8 GB checks were not run.
  - [/] The two CM2-C app bugs and the open course cases (12 December 2026, CM2-D). Finish Sketch works after a refused line edit preview, and a new dimension relation's label shows its value before the solve. New: Power trim drag trace and click and move; Trim to closest drag to extend; Dynamic extend to the apparent intersection of a chosen boundary out of reach; Display instance count for sketch patterns; Dynamic Mirror while drawing; a line ending square on the mirror line merged with its mirror. Corner on arcs and a chamfer of lines that do not meet got native cases. `cm2.open_cases` and `cm2.open_cases_native` pass, the latter at Cocoa 100–200 % on the available Mac. 58 of 59 CM2 cases and 34 of 35 rows pass on the available Mac; a face picked directly in Offset Entities is not built (it needs an Offset support kind). CM2.a, c and e pass on the available Mac; CM2.b and d stay In progress ([decision](docs/decisions/core-modeling-cm2-d-open-cases.md), [verification](docs/testing/core-modeling-cm2-d-fixes-open-cases.md)). Windows, Linux, device and 8 GB checks were not run.
- [x] **CM3: Dimensioning & Driving Geometry** — Driving/reference dimensions, true path length, grouped ordinates, constrained drag, Fully Define proposals. The roadmap boxes stay unchecked because the task records are filed as Blocked for full acceptance.
- [x] **CM4: Datums & Associative Sketch Support**
  - [x] CM4.a: Typed geometry references & dependency validation.
  - [x] CM4.b: Exact datum planes/axes engine & worker preview.
  - [x] CM4.c: Durable support persistence & topology evolution tracking.
  - [x] CM4.d: Native datum selection, viewport display & Normal To navigation.
  - [x] CM4.e: Native support authoring & upstream plane/axis repair workflows.
- [x] **CM5: Complex Features & Draft** — on the available Mac; full course and platform acceptance remains Blocked.
  - [x] CM5.a: Intent contracts (contours, independent starts/ends, thin features, draft).
  - [x] CM5.b: Exact transient modeling previews in the CAD worker.
  - [x] CM5.c: Durable persistence, Boolean provenance & explicit repair.
  - [x] CM5.d: Native on-screen depth/thickness/draft manipulators & authoring, verified at five scales (100–200% DPR).
  - [x] CM5.e: Course workflow verification, on the available Mac. Reopened on 6 December 2026: the earlier cases were rectangle stand-ins, not the course profiles. Closed on 9 December 2026; merged by pull request #8 after hosted CI passed on all three systems.
    - Done: T5 Tutorials 1–3 and the T6 contours, sketch reuse and open-cut sides on the actual course profiles ([evidence](docs/testing/core-modeling-cm5-e-course.md)).
    - Done: generated examples for open thin, thin revolve and standalone draft, which have no dimensioned course example.
    - Done: native replay on seeded course sketches at five Cocoa scales ([evidence](docs/testing/core-modeling-cm5-e2-native-course.md)).
    - Done: upstream and failure mutations on the course models through the project store, with one edit, cancel, worker restart and reopen sequence replayed natively at five Cocoa scales ([evidence](docs/testing/core-modeling-cm5-e3-course-mutations.md)). This replaces a rectangle stand-in. It fixed one defect (a planar sketch could not be attached to a feature face) and recorded open limits, including a reference-ended direction on the T5 Tutorial 1 profile being refused by the 256 KiB topology-history admission.
    - Done on the open review branch (9 December 2026): the five course models built natively with nothing seeded. Every sketch is drawn on the canvas, related, dimensioned and solved to fully defined, and the features are built from it; `cm5.drawn_courses` passes at five Cocoa scales with synthetic input ([evidence](docs/testing/core-modeling-cm5-e-native-course-sketches.md)). Two desktop changes were needed, and twelve deviations from the course are recorded: for example Convert Entities cannot share a sketch with drawn lines, face edges cannot be referenced from a sketch, and Sketch Fillet is not offered by the desktop.
    - Done on the second open review branch (9 December 2026): the fourteen coverage rows that had no accepted native build each have one. `cm5.course_rows` passes at five Cocoa scales with synthetic input ([evidence](docs/testing/core-modeling-cm5-e-coverage-rows.md)). Thirteen are on a course sketch or a course body and one, open thin, on a generated example. The course performs none of these variants: each is one changed setting of a course feature or one feature added to a course body, with an exact measurement, undo, redo, one upstream change or refused setting, save and reopen. No production source changed.
    - Done (e.5): the [CM5 coverage matrix](task.md) names real tests for all 29 rows, and the page-indexed register states the implementation, engine, storage, native and full-acceptance outcome of each. 28 rows have an accepted native build on a course sketch or body (15 are course steps, 13 are variants the course does not perform); open thin has one on a generated example.
    - Decided on 9 December 2026 ([decision](docs/decisions/core-modeling-cm5-upstream-follow.md)): a reference to a body face, edge or vertex now follows an upstream change that keeps the referenced result's topology, and is otherwise refused until it is replaced explicitly (repaired on the open review branch; [verification](docs/testing/core-modeling-cm5-upstream-follow.md)). A zero start offset is accepted and an over-thick open thin wall is built trimmed; both are intended and the matrix is corrected.
    - Blocked: full acceptance. Not exercised natively: picking these references in the viewport, curved-face starts and ends, candidate repair on a course model.
- [x] **CM6: Hole Wizard, Ribs, Patterns & Treatments** — [review repairs and scoped evidence](docs/testing/core-modeling-cm6-review.md). General face-set blends and hold lines remain Blocked (R1); full course acceptance remains open.
  - [x] CM6.a: Versioned semantic contracts and bounded typed references.
  - [x] CM6.b: Supported exact adapters repaired; closed-face repetition verified.
  - [x] CM6.c: Durable metadata, deterministic replay, save/reopen, undo/redo and explicit repair.
  - [x] CM6.d: Supported native authoring and edit workflows verified at five scales (100–200% DPR).
  - [x] CM6.e: Analytical/native regressions and course model workflows verified.
  - [/] CM8-6-A (12 December 2026): an exact full round for prismatic ribs, the face fillet of adjacent face sets (face sets picked in the graphics area) and feature-pattern Instances to Skip (picked in the graphics area, resumed from the list; manifest `;cm8-cm6-options=1`, reader rank 26). `cm6.blend_experiment` records why OCCT's edge fillet was not used and what stays R1 ([decision](docs/decisions/core-modeling-cm8-cm6-restrictions.md), [verification](docs/testing/core-modeling-cm8-cm6-restrictions.md)). Windows, Linux, device and 8 GB checks were not run.
- [x] **CM7: 3D Curves & Spatial Sketches** — [evidence](docs/testing/core-modeling-cm7-review.md).
  - [x] CM7.a: Spatial entities, plane-relative relations, active drafting plane, derived curve contracts and graph validation.
  - [x] CM7.b: Separate Eigen spatial solver and worker-owned exact derived curves (projected, composite, helix/spiral).
  - [x] CM7.c: Durable definitions, atomic edits, replay and explicit reference repair.
  - [x] CM7.d: Native spatial sketching, dimensions, plane switching and branch selection at five scales.
  - [x] CM7.e: Projected/chair paths, failure cases, regression/native evidence and completion review.
- [x] **CM8: Sweeps, Lofts & Shells** — [evidence](docs/testing/core-modeling-cm8-review.md). Several sweep and loft guides, loft end constraints (normal or direction vector, tangent length), several connectors and loft sections with holes were added in CM8-6-A (12 December 2026); loft Tangent to face stays unsupported.
  - [x] CM8.a: Versioned shell/sweep/loft contracts, result types, connector correspondence and graph validation.
  - [x] CM8.b: Exact worker adapters for shell, pipe-shell sweep and lofts; volume tools refuse nonsolid outputs.
  - [x] CM8.c: Durable definitions, topology history, atomic rebuild and explicit repair.
  - [x] CM8.d: Native face/path/section/guide selection and connector handles at five scales.
  - [x] CM8.e: Course workflows (T8 shell, pipe, chair frame + mirror, impeller + circular pattern, multisection loft).
- [/] **CM9: Offline Catalogs, Materials & Evaluation Tools** — Implemented and verified on the development build on 22 November 2026 ([evidence](docs/testing/core-modeling-cm9-review.md)): materials, mass and section properties, appearance overrides, display modes, named section views and catalog hole sizing. The milestone is not complete:
  - [/] CM9.a: The [catalog register](docs/research/core-modeling-catalog-sources.md) is frozen and lists each dataset as Permitted. The task record still says no redistribution gate is closed.
  - [/] CM9.b–d: Engine, persistence and native workflows work for the sizes the catalog holds.
  - [ ] CM9.e: Broad coverage is required and not met. The bundled hole catalog resolves only M5, M6, M8, 1/4-20 and 1/4-18 NPT, and most standards have M8 only.
  - [/] Catalog breadth and the gate re-check (12 December 2026, CM9-A). The builtin-2 hole catalog covers every Hole Wizard standard and type with sourced sizes (ISO metric M1.6–M42 clearance and tapped holes including fine pitches, counterbores, countersinks, UNC/UNF #0–1 in, NPT 1/8–2 in), each table citing its sources and checked for consistency by `tools/hole_catalog.py`; unsourceable sizes are left out and listed. builtin-1 stays frozen; builtin-2 holes need the `;hole-catalog-v2=1` manifest (reader rank 25). The cosmetic thread type selects a thread size table (CM-272). `cm9.catalog_breadth`, `cm9.catalog_tables` and `cm9.catalog_native` pass, the last at Cocoa 100–200 % on the available Mac. The redistribution and value-verification gate (R2) stays Blocked for the user's or a lawyer's decision ([decision](docs/decisions/core-modeling-cm9-a-catalog-breadth.md), [verification](docs/testing/core-modeling-cm9-a-catalog-breadth.md)). Windows, Linux, device and 8 GB checks were not run.

---

## 3. SolidWorks Parity (SP-A to SP-S)

All phases are implemented, verified natively on this Mac, committed and pushed on
`review/sw-parity-<letter>-2026120x` branches. See [evidence](docs/testing/sw-parity.md)
and the per-phase list in [task.md](task.md).

- [x] **SP-A to SP-F** — canonical Part history, FeatureManager tree, SolidWorks look and controls, sketching inside the 3D viewport, PropertyManager pattern, UI-only workflow test.
- [x] **SP-G to SP-I** — PropertyManager group boxes and unit values, sketch selection and Hide/Show in 3D, Suppress/Unsuppress/Delete for modeling intents.
- [x] **SP-J to SP-M** — parent/child for Suppress and Delete, rollback bar, stored feature names and Rename, Parent/Child Relationships dialog.
- [x] **SP-N to SP-S** — Hide/Show kept between sessions, sketch picking respects the part, parent/child for history features, Suppress and rollback for sketches, curves and datums, rotating the view while sketching.

---

## 4. Other Work Since 5 December 2026

- [x] **Open STEP and IGES from File > Open**, framed in the Isometric view, with a fix for single-solid STEP files wrapped in one mapped item (`review/cm5-e2-with-open-cad-files-20261206`).
- [x] **MCP server, slice 1** — `datumforge-mcp` lets an AI client sketch a rectangle, extrude, measure, save and close a project (`review/mcp-server-slice1-20261207`). See [decision](docs/decisions/mcp-server.md). It is outside R1 acceptance.
- [x] **Sketch line chains** — the canvas keeps focus and a line chain ends as in SolidWorks (`review/sketch-line-chain-20261208`).
- [x] **Hosted CI for Linux, Windows and macOS** — GitHub Actions builds the dependencies and the app from source and runs the suite headless on all three (`review/ci-windows-linux-20261208`). See [evidence and limits](docs/testing/hosted-ci.md).
- [x] **Windows defects found by the first CI runs** — Save, export, migration and PDF output could not rename their staging file into place, and the feature panel's region list lost its nesting under MSVC. Both are fixed and covered by the Windows CI job; neither has been exercised in a real Windows session.
- [x] **Source formatting** — `apps/mcp/main.cpp` now passes the pinned format check (`review/mcp-format-20261208`).

---

## 5. Smart Dimension Interaction Parity

See [evidence](docs/testing/smart-dimension-parity.md) and the
[acceptance matrix](docs/research/smart-dimension-acceptance.json).

- [x] **Task A: Acceptance Matrix & Baseline Plan** — page-indexed matrix (`review/smart-dimension-a-20261104`).
- [/] **Task B: Persistent Smart Dimension Mode** — Selecting/Placing/EditingValue states, flyout, repeated placement; focused tests and five-scale native runs passed. Its ten matrix rows are still recorded as Not started/Open.
- [ ] **Task C: Selection & Inference Rules** — orientation inference, point-line perpendicular distance, angular sector solving.
- [ ] **Tasks D–G: Compact Modify, Advanced Graphics & Drawing Import** — not started.

---

## 6. Platform & Acceptance Gates

- [x] **macOS arm64 development build:** native build, CTest suite and 100–200% scaling verified.
- [x] **Physical 8 GB on this Mac:** Module 11 benchmarks B0–B4 are within the SRS §6 budgets on the Apple M2 8 GB host.
- [/] **Windows / Linux, headless:** Linux x86_64 (Ubuntu 24.04, GCC 13.3) and Windows x86_64 (Windows Server 2025, MSVC 19.52) build from source and pass 134 of 134 tests on hosted CI runners. See [hosted CI evidence](docs/testing/hosted-ci.md).
- [~] **Windows / Linux, real machines:** Blocked. No rendering through OpenGL, desktop session, Windows 11, display scaling, 8 GB hardware run, packaging or installation has been checked on either system.
- [~] **macOS x86_64 and macOS 13 minimum:** Blocked. Only an arm64 host is available.
- [~] **VoiceOver / NVDA / Orca and physical input devices:** Blocked.
- [~] **Apple Developer ID notarization:** Blocked. The package is ad-hoc signed.
- [~] **6.1b — import job limits:** Progress, cancellation, admission limits and sampled footprints pass on this Mac. Parser cancellation latency, kernel peak-memory guarantees, orphan staging cleanup proof and full B4/platform acceptance are Blocked.
- [~] **6.4c — hostile exchange inputs:** Truncated, oversized, record-expansion and parser-failure files, an injected disk-full error and canceled exports pass on this Mac. Full hostile-kernel expansion, physical disk-full/power-loss and platform containment are Blocked.
- [~] **7.4c — portable assemblies and resources:** Reopen without originals, unload/reload, cache release and sampled B3 footprints pass on this Mac. The full NFR-002 steady/peak/shared/GPU/FPS matrix and platform acceptance are Blocked.
