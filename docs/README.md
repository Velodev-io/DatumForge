# DatumForge — specification set

**Version:** 0.1 · **Date:** 19 October 2026 · **Status:** Prior Modules 1–3 Mac evidence preserved; Module 3 input repair and authorized Module 4.0 UI verified on available Mac; full matrix Blocked; Module 4 exact features verified on available Mac; Module 5 verified for available-Mac scope; full resource/platform acceptance Blocked; Module 6 authorized on 21 October 2026; available-Mac Part exchange/copy verification recorded; full resource/platform gates Blocked; Module 7 explicitly authorized on 21 October 2026; assembly implementation and available-Mac verification complete; Modules 8–10 authorized on 22 October 2026; available-Mac verification complete; full acceptance Blocked; Modules 11–12 later authorized and verified on the available Mac in November 2026; the earlier stop before Module 11 no longer applies. Status reviewed 8 December 2026.

This project will deliver a native, offline-first mechanical CAD application for macOS, Windows, and Linux, with a SolidWorks-familiar workspace and an **8 GB system RAM minimum**. DatumForge is the product name; the local workspace name does not imply complete SolidWorks compatibility.

## Read and implement in this order

| Document | Responsibility |
|---|---|
| [SRS](SRS.md) | What the product must do, release scope, measurable requirements, and acceptance scenarios |
| [SDD](SDD.md) | How components, model state, geometry, references, storage, and UI cooperate |
| [Step Zero](STEP_ZERO.md) | Repository, toolchains, dependency choices, feasibility experiments, fixtures, and evidence before production implementation |
| [Technical specification](TECH_SPEC.md) | Implementable contracts and numbered Modules 0–12 with lettered tasks and required tests |
| [Traceability](TRACEABILITY.md) | Requirement → design section → implementation module → acceptance test mapping |
| [References](REFERENCES.md) | Sources, historical planning convention, evidence boundaries, and research links |

The format follows the earlier DeskCore plan: **Module 0 → Module 1 → Module 2**, and within each module **1.1 → 1.1a → 1.1b**. Every module names its purpose, prerequisites, required tests, pass criteria, and completion check. All engineering checkboxes begin unchecked. A document being written does not mean its requirements have been implemented or its tests have passed.

## Authority and changes

- The latest explicit user instruction controls scope. The user raised the original 4 GB goal to **8 GB**; 4 GB is not a release requirement.
- SRS owns product behavior and acceptance budgets. SDD owns design. TECH_SPEC owns concrete contracts and implementation sequence. STEP_ZERO owns initial feasibility gates. Link to the owner instead of silently redefining it.
- Proposed OS versions, dependency versions, performance budgets, and workload sizes require Step Zero evidence. They are not current measured capability claims.
- Record changes across affected documents, traceability, fixtures, and tests together. Never relax a failed acceptance target silently.
- Deferred capabilities must not appear as functioning controls. Future scope is distinct from an unfinished R1 requirement.
- Core R1 workflows shall work without an account, cloud backend, browser runtime, or SolidWorks installation. Optional future integrations must preserve that property.

## Current status

| Item | Status |
|---|---|
| Public SolidWorks research and UI atlas | Available; see References for limitations |
| SRS, SDD, TECH_SPEC, Step Zero | Written as proposed specifications |
| Dependency integration / native application | Native shell/worker, persistence and planar sketch/constraint/expression editing implemented on Mac; see [Module 3 evidence](testing/module-3.md) |
| Windows, Linux, or Mac product builds | Mac development build tested; macOS arm64 release package built and its installed smoke suite passes ([Module 12 evidence](testing/module-12.md)); ad-hoc signed, notarization Blocked; Linux and Windows x86_64 build and pass the suite headless on hosted CI ([evidence and limits](testing/hosted-ci.md)), with real-machine use Blocked; macOS x86_64 Blocked |
| Real 8 GB workload validation | Run on the physical 8 GB Mac ([Module 11 evidence](testing/module-11.md)); Windows/Linux 8 GB systems and the 6.1b/6.4c/7.4c resource gates Blocked |
| Document metadata, saved/recoverable revisions, semantic undo/redo | Available-Mac foundation tested; full requirement acceptance Blocked |
| Planar sketches, constraints and expressions | Available-Mac implementation including [later input/direct-editing repair](testing/module-3-input-repair.md); see [Module 3 evidence](testing/module-3.md) |
| Command tabs / left PropertyManager / direct sketch editing | Available-Mac [input repair](testing/module-3-input-repair.md) and [4.0 workspace evidence](testing/module-4.md); physical-device/full platform acceptance Blocked |
| Solid features and measurement | Module 4 implementation; available-Mac verification in [Module 4 evidence](testing/module-4.md) |
| Dependencies, history and reference repair | Available-Mac [Module 5 evidence](testing/module-5.md); full live-object/resource/platform acceptance Blocked |
| Neutral exchange / portable Part copies | Module 6 implementation; [available-Mac verification](testing/module-6.md) recorded; assembly closure extends in Module 7; drawings and broader resource/platform acceptance remain pending |
| Rigid assemblies, mates, loading and interference | Module 7 implemented; [available-Mac verification](testing/module-7.md) complete; 7.4c full resource acceptance remains Blocked; full resource/platform acceptance Blocked |
| Drawings, unified interaction and recovery hardening | Modules 8–10 implemented; available-Mac verification complete; full platform/resource/assistive-technology acceptance Blocked |
| Performance acceptance and packaging | Modules 11–12 implemented; available-Mac verification in [Module 11](testing/module-11.md) and [Module 12](testing/module-12.md) evidence; other platforms Blocked |
| CM0–CM9 core-modeling expansion | Authorized; CM4, CM6, CM7 and CM8 tasks and CM5.a–d have production implementation and available-Mac verification; CM3 passes the same checks with its records filed as Blocked for full acceptance; CM1 and CM2 have verified slices (CM1 relations to projected model edges and vertices merged by pull request #9); CM5.e is closed for the available-Mac course scope and merged, and face, edge and vertex references now follow upstream edits that keep topology (review branch); CM9 works for a small bundled catalog, with its redistribution and broad-coverage gates open; no coverage row is closed for full acceptance; see the [roadmap status](CORE_MODELING.md#status-at-8-december-2026) and [execution evidence](testing/core-modeling.md) |
| SolidWorks parity SP-A to SP-S | Implemented with native verification on this Mac; see [parity evidence](testing/sw-parity.md) |
| Smart Dimension parity | Task A complete; Task B mode implemented, matrix rows not closed; Tasks C–G not started; see [evidence](testing/smart-dimension-parity.md) |
| STEP/IGES File > Open and MCP server slice 1 | Implemented on review branches in December 2026; the [MCP server](decisions/mcp-server.md) is outside R1 acceptance |
| Merge state | `main` holds all work listed here; pull request #2 merged the review-branch stack on 8 December 2026 |

Module 0 experiments remain isolated under tests and tools. The user authorized Modules 1 and 2 on 19 October 2026. Their available-Mac implementation and tests are recorded separately. Cross-platform completion remains Blocked. The user explicitly authorized Module 3 in the subsequent instruction; its implementation and verification are recorded in [Module 3 evidence](testing/module-3.md). The subsequent instruction on 20 October authorizes Module 3 input/direct-editing repair followed by Module 4.0a–c UI and verification. The user subsequently authorized all remaining Module 4 tasks starting with 4.1a on 20 October 2026. Module 5 was subsequently authorized and has available-Mac verification; Module 6 was authorized on 21 October 2026; Module 7 was explicitly authorized on 21 October 2026, leaving Module 6.1b/6.4c for later; that historical stop was superseded by explicit Modules 8–10 authorization on 22 October 2026, with a stop before Module 11 that later authorizations removed. Unavailable platform and hardware checks remain Blocked.

The checklist for the whole project is [PROJECT_STATUS.md](../PROJECT_STATUS.md). The sections below are a dated record; a statement there that Module 11 is excluded or not started describes the date it was written.

## Workspace UI scope

The user requested explicit UI scheduling on 20 October 2026. [Module 4.0a–c](TECH_SPEC.md#40--align-the-native-modeling-workspace-before-adding-solid-tools) adds Features/Sketch/Evaluate command tabs, a left PropertyManager shared with the model tree, and the overall modeling layout before solid-feature controls. Module 9 completes consistency and accessibility across document types. The user subsequently authorized this implementation order. These UI tasks are implemented and verified for available-Mac scope in [workspace evidence](testing/module-4.md), with full native/device acceptance Blocked. The next instruction explicitly authorized remaining Module 4 exact features; [feature adapter decisions](decisions/module-4-features.md) define that implementation. The authorized boundary at that time was before Module 11; Module 5 feasible implementation and available-Mac verification are complete; 5.4c full resource acceptance remains Blocked.

## Checking the specification set

From the workspace root, run `python3 docs/scripts/check_specs.py --write-report`. This checks local links, requirement/test IDs, traceability coverage, module structure, and evidence references for checked tasks. The generated [SPEC_VALIDATION.json](SPEC_VALIDATION.json) records document hashes and structural results. It does not run application tests or establish CAD feasibility.


Modules 8–10 were explicitly authorized together on 22 October 2026, in order,
with no commit or push. [Drawing contracts](decisions/module-8-drawings.md),
[interaction/privacy contracts](decisions/module-9-interaction.md), and
[recovery contracts](decisions/module-10-recovery.md) record implementation scope.
Durable evidence is maintained in [Module 8](testing/module-8.md),
[Module 9](testing/module-9.md) and [Module 10](testing/module-10.md).
Module 6.1b/6.4c and 7.4c remain deferred and Blocked. Module 11 was not started at that time.

[Centerpoint Arc interaction repair](testing/module-3-centerpoint-arc.md) records the explicit 22 October follow-up to Module 3.1b, including the selected SolidWorks-style pointer sequence and separate validation evidence. It does not start Module 11.

[All-arc behavior and geometry graph comparison](testing/module-3-all-arcs.md) records the subsequent explicit request for all three methods and the EDP Exam attachment comparison. It extends the earlier Centerpoint evidence; full acceptance remains Blocked.

## Authorized core-modeling expansion

The user authorized [CM0–CM9](CORE_MODELING.md) on 22 October 2026, after Module 10
and before Module 11. [Coverage](research/core-modeling-coverage.json) schedules
the T2–T8 variants; [evidence](testing/core-modeling.md) distinguishes production
work from isolated feasibility. This authorization does not close deferred gates
or authorize Modules 11–12 or assembly/drawing expansion. Local feature commits
were separately authorized on 25 October; no merge or push was authorized.

CM4.a adds production typed geometry references and a shared model dependency
validator, integrated with current feature planning and Pierce. Its
[scoped evidence](testing/core-modeling-cm4-a.md) distinguishes graph contracts
from the still-open exact datum/support, persistence, native UI and course
workflows in CM4.b–e.

On 1 November the user authorized committing and pushing each successfully
verified module/task on its review branch. This supersedes the historical
no-push restrictions above; review before merge and all scope/acceptance gates
remain in effect. The standing workflow is recorded in `AGENTS.md`.

CM4.b adds the exact datum/associative support engine and read-only worker
previews: [implementation/evidence](testing/core-modeling-cm4-b.md). Durable
support definitions and topology evolution/repair remain CM4.c; native datum
controls/navigation remain CM4.d. Engine previews do not close those gates.

CM4.c adds durable original support definitions, unique reference-evolution
evidence and explicit worker repair: [implementation/verification](testing/core-modeling-cm4-c.md).
CM4.c production implementation and available-Mac development verification passed
(87 enabled tests and scoped static checks). Native controls remain CM4.d and
full workflows/acceptance remain CM4.e.

CM4.d adds native selection/visibility of accepted datum outputs and sketch planes,
worker-owned display inspection and arbitrary-plane Normal To:
[implementation and available-Mac native verification](testing/core-modeling-cm4-d.md).
All 88 enabled CTests, 12 changed-source analyses and native checks at five effective
scales passed. Support authoring, CM4.e course workflows and full acceptance remain
open; deferred gates and the stop before Module 11 are preserved.

CM4.e adds typed native datum/support/conversion authoring, complete original-model
submission from feature/sketch editors and explicit repair of pending upstream
drafts. [Available-Mac workflow verification](testing/core-modeling-cm4-e.md) passed
89 enabled tests, 11 changed-source analyses and 24 native cases at each of five
effective scales. Full source-course/platform/device/resource acceptance remains
Blocked; coverage rows remain In progress. CM5 and Module 11 were not started.

CM5.a now defines versioned contour, independent extrude start/end/direction,
thin extrude/revolve and draft contracts with structural dependency validation.
[Available-Mac contract verification](testing/core-modeling-cm5-a.md) passed all
90 enabled CTests, pinned format, both changed-source Clang analyses and
ownership/structural checks; 263 frozen source/configuration hashes matched.
These definitions are not yet accepted exact features or native tools. CM5.b–e
remain open; all 29 CM5 workflow rows remain In progress and full acceptance stays
Blocked. Deferred gates and the stop before Module 11 are unchanged.

CM5.b adds exact transient modeling through the existing read-only worker preview:
selected regions, starts/extents, independent directions/draft, thin extrude/revolve,
open cuts and standalone draft. [Scoped available-Mac verification](testing/core-modeling-cm5-b.md)
passed all 94 enabled CTests, nine Clang analyses, pinned format and ownership/
structural checks; all 274 source/configuration hashes matched. Unsupported draft
combinations and the broader exact course corpus are documented. New definitions
are not yet saved or exposed through new native controls; CM5.c–e and full
acceptance remain open/Blocked. Deferred gates and Module 11 are unchanged.

CM5.c adds durable persistence for version-1 modeling intents, deterministic
Boolean/draft provenance, sticky reader manifest markers, omitted-versus-empty
intent preservation and atomic reference candidate inspection and repair.
[Available-Mac persistence verification](testing/core-modeling-cm5-c.md) passed
all 97 enabled CTests, 12 changed-source Clang analyses, pinned format and
structural checks; all 280 source/configuration hashes matched. New definitions
are not yet exposed through native authoring or on-screen manipulators; CM5.d–e
and full course/platform/device/resource acceptance remain open/Blocked. Deferred
gates and Module 11 are unchanged.

CM5 native review defects have [scoped repairs and available-Mac verification](testing/core-modeling-cm5-review.md): a full 98-test regression run, affected ownership/test-harness follow-up, ten Clang analyses and five observed Cocoa/OpenGL scales. Reference/body-stage selection, contour boundaries, parameter round trips, native handles and explicit pending repair are covered. Complete source-course and platform/device/resource acceptance remain open; this does not close CM5.d/e or start Module 11.

CM6 review repairs and closure are recorded in [current CM6 evidence](testing/core-modeling-cm6-review.md).
Supported production/available-Mac verification is complete, with closed-face
repetition verified, while face blends and catalog data remain Blocked per R1/R2.
CM6 is complete on available-Mac development build; no later module was started at that time.

## Work after CM6

- CM7, CM8 and CM9 have evidence in [CM7](testing/core-modeling-cm7-review.md),
  [CM8](testing/core-modeling-cm8-review.md) and [CM9](testing/core-modeling-cm9-review.md).
  CM9's catalog gates are open; see the [roadmap](CORE_MODELING.md#cm9--catalogs-materialevaluation-and-model-display).
- Modules 11 and 12 were authorized on 22 and 23 November 2026:
  [Module 11 evidence](testing/module-11.md), [Module 12 evidence](testing/module-12.md),
  [installation guide](user-guide/INSTALLATION.md).
- The SolidWorks parity program SP-A to SP-S ran on 4–5 December 2026:
  [evidence](testing/sw-parity.md).
- CM5.e was reopened on 6 December 2026: [course evidence](testing/core-modeling-cm5-e-course.md),
  [native replay](testing/core-modeling-cm5-e2-native-course.md),
  [course mutations](testing/core-modeling-cm5-e3-course-mutations.md),
  [course sketches drawn natively](testing/core-modeling-cm5-e-native-course-sketches.md),
  [native builds for the remaining coverage rows](testing/core-modeling-cm5-e-coverage-rows.md).
  It was closed on the available Mac on 9 December 2026 and merged by pull request #8.
- CM1 relations to projected model edges and vertices (9 December 2026):
  [decision](decisions/core-modeling-cm1-model-edge-operands.md),
  [verification](testing/core-modeling-cm1-model-edge-operands.md).
- References follow upstream edits; the CM5.e findings decided (9 December 2026):
  [decision](decisions/core-modeling-cm5-upstream-follow.md),
  [verification](testing/core-modeling-cm5-upstream-follow.md).
- CM1 converted circles and arcs stay circular (10 December 2026):
  [decision](decisions/core-modeling-cm1-analytic-conversion.md),
  [verification](testing/core-modeling-cm1-analytic-conversion.md).
- CM1 converted ellipses, and spline and ellipse operands of projected edges
  (10 December 2026): [decision](decisions/core-modeling-cm1-conic-conversion.md),
  [verification](testing/core-modeling-cm1-conic-conversion.md).
- CM1 spline operands of projected edges, natively (10 December 2026):
  [verification](testing/core-modeling-cm1-spline-native.md).
- CM1 a drawn ellipse tangent to a projected edge, and upstream edits through the
  desktop (11 December 2026):
  [verification](testing/core-modeling-cm1-a-native-ellipse-upstream.md).
- CM1 picking relation members on the sketch canvas and conversion sources in the 3D
  viewport (11 December 2026): [decision](decisions/core-modeling-cm1-picking.md),
  [verification](testing/core-modeling-cm1-b-picking.md).
- CM1 relation rows CM-258 to CM-263: line relations with projected edges, plane and
  axis traces, relation management, the pop-up relation toolbar and Perimeter Circle
  (11 December 2026): [decision](decisions/core-modeling-cm1-relation-rows.md),
  [verification](testing/core-modeling-cm1-c-relation-rows.md).
- CM1-D per-variant acceptance of every CM1 row, native repair and upstream edits on
  converted sketches, face sources and Convert Entities while sketching (11 December
  2026): [decision](decisions/core-modeling-cm1-acceptance.md),
  [verification](testing/core-modeling-cm1-d-acceptance.md).
- CM2-A native controls for every sketch editing operation (11 December 2026):
  [decision](decisions/core-modeling-cm2-native-controls.md),
  [verification](testing/core-modeling-cm2-a-native-controls.md).
- CM2-B engine gaps: Instances to Skip, editable sketch patterns (manifest rank 24), Keep
  constrained corners, shared-radius fillets, offsets of converted geometry and command
  icons (11 December 2026): [decision](decisions/core-modeling-cm2-engine-gaps.md),
  [verification](testing/core-modeling-cm2-b-engine-gaps.md).
- CM2-C T3 course corpus and per-variant acceptance of the CM2 rows; CM2.a and CM2.c pass
  on the available Mac (12 December 2026):
  [decision](decisions/core-modeling-cm2-course-acceptance.md),
  [verification](testing/core-modeling-cm2-c-course-acceptance.md).
- CM2-D the two app bugs CM2-C recorded and the open CM2 course cases: Power trim drag trace
  and click and move, Trim to closest drag to extend, Dynamic extend to the apparent
  intersection, Display instance count, Dynamic Mirror while drawing and merged mirrors;
  CM2.e passes on the available Mac (12 December 2026):
  [decision](decisions/core-modeling-cm2-d-open-cases.md),
  [verification](testing/core-modeling-cm2-d-fixes-open-cases.md).
- CM8-6-A loft and sweep restrictions, exact full round, face fillet of adjacent sets and
  feature-pattern Instances to Skip (manifest rank 26):
  [decision](decisions/core-modeling-cm8-cm6-restrictions.md), [verification](testing/core-modeling-cm8-cm6-restrictions.md).
- CM9-A hole catalog breadth: the sourced builtin-2 catalog, catalog versions (manifest rank
  25), thread size tables (CM-272) and the redistribution gate re-check, left for the user's
  or a lawyer's decision (12 December 2026):
  [decision](decisions/core-modeling-cm9-a-catalog-breadth.md),
  [verification](testing/core-modeling-cm9-a-catalog-breadth.md).
- CM0.a coverage register reconciliation and the 15 decided rows (11 December 2026):
  [verification](testing/core-modeling-cm0-a-reconciliation.md).
- On 5 December 2026 the user approved merging the review branches into `main`.
  Pull request #2 merged the stack on 8 December 2026.
