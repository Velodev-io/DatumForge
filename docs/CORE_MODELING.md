# DatumForge core-modeling expansion

Version 0.1. Authorized 22 October 2026 by the user's direct request to implement
the T2–T8 plan. Execute after Module 10 and before Module 11. Local feature
commits were separately authorized on 25 October; no merge/push without review.
Preserve 6.1b/6.4c/7.4c and all historical evidence. No assembly/drawing expansion.

## Status at 8 December 2026

Later instructions changed the limits above. Pushing verified work on review
branches was authorized on 1 November 2026. Modules 11 and 12 were authorized
afterwards and are recorded in [Module 11](testing/module-11.md) and
[Module 12](testing/module-12.md) evidence. On 5 December 2026 the user approved
merging the review branches into `main`; pull request #2 merged the stack on
8 December 2026.

| Milestone | State on the available Mac | Open |
|---|---|---|
| CM0 | CM0.a, b, d and e pass; the register was reconciled and, on the user's decision, 15 course options were added as rows (11 December 2026) | CM0.c Blocked |
| CM1 | Rectangle, slot, conic/spline, relation and Pierce slices pass; relations to projected straight edges and vertices pass (9 December 2026); projected parallel circles and arcs stay circular, other circles and ellipses elliptical, and spline and ellipse operands of projected edges pass (10 December 2026); the spline operands also pass natively (10 December 2026); a drawn ellipse tangent to a projected edge and upstream edits that the conversion follows pass natively (11 December 2026); relation members picked on the canvas and conversion sources picked in the viewport pass natively (11 December 2026) | Native repair after a topology change; converting a model edge picked while editing a sketch; per-variant acceptance |
| CM2 | Straight-line trim/extend slice passes; every engine operation has native controls verified at five Cocoa scales (CM2-A); Instances to Skip, editable sketch patterns, kept fillet corners, shared-radius fillets and offsets of converted geometry pass natively (CM2-B); the T3 tutorials are built natively against a kernel-free oracle and every CM2 row records per-variant acceptance (CM2-C); 58 of 59 course cases pass natively, including the Power trim trace, Dynamic Mirror while drawing and Display instance count (CM2-D) | CM2.a, c and e pass on the available Mac (CM2-C, CM2-D); CM2.b and d: a face picked directly in Offset Entities |
| CM3 | Implementation and development verification pass | Full course/platform acceptance (records filed as Blocked) |
| CM4 | CM4.a–e pass | Full course/platform acceptance |
| CM5 | CM5.a–e pass; references follow upstream edits that keep topology | Full course/platform acceptance |
| CM6 | CM6.a–e pass for the supported subset; exact full round for prismatic ribs, face fillet of adjacent face sets and feature-pattern Instances to Skip pass natively (CM8-6-A) | General face-set blends and hold lines Blocked (R1) |
| CM7 | CM7.a–e pass | Full course/platform acceptance |
| CM8 | CM8.a–e pass for the supported combinations; several sweep and loft guides, loft end constraints with tangent length and direction vector, several connectors and sections with holes pass (CM8-6-A) | Restrictions listed under CM8 |
| CM9 | Implementation and development verification pass; the builtin-2 hole catalog covers every Hole Wizard standard and type with sourced sizes, catalog versions and thread size tables (CM9-A) | Redistribution and value-verification gate (R2), for the user's or a lawyer's decision |

No coverage row is closed for full acceptance: of 272 rows, 246 are In progress
and 26 are Blocked (after the 11 December 2026 reconciliation and additions). Windows, Linux, physical devices and installed-release checks
are Blocked for every milestone. [PROJECT_STATUS.md](../PROJECT_STATUS.md) holds
the whole-project view.

## Completion contract

The [coverage register](research/core-modeling-coverage.json) is the additive CM
requirements/traceability register. Each row names source PDF pages, milestone,
lettered tasks, an analytical-fixture identifier and a native-workflow identifier.
Identifiers scheduled for implementation are not executable tests or evidence.
Every described variant must have actual passing evidence to close its row.
The [execution record](testing/core-modeling.md) distinguishes feasibility,
implemented production slices and whole-milestone/full-platform acceptance.

Retain pinned native C++/Qt/OCCT/PlaneGCS/Eigen, offline core, SI semantics and the
physical 8 GB baseline. The desktop owns drafts/display geometry; the sole worker
owns exact curves, solving, caches and writes. No kernel/SQL objects in the UI.
No new visible functioning controls may claim an unimplemented operation.

## Shared architecture work

Extend evaluation into a graph of sketches, datums, derived curves and solids;
face-attached sketches depend on their producing feature. Typed references carry
document/entity/topology role plus optional endpoint/parameter. Resolve missing
or ambiguous topology explicitly, never by display index. Persist versioned
semantic collections in existing SQLite tables with a new compatibility manifest;
read old projects and upgrade on copies. Older readers refuse new semantics.

Add versioned PreviewModelEdit/CommitModelEdit for atomic multi-collection edits,
retaining revisions, request deduplication, undo and recovery. Distinguish solid,
surface and reference-curve results; volume tools refuse nonsolids. Coalesce exact
previews into one running computation and one replaceable pending draft. Preserve
current admission caps; increased limits require measurements, not assumptions.

## Lettered execution tasks

Each milestone follows **a contracts → b engine → c persistence → d native UI →
e verification**. Do not mark an entire milestone complete for a partial slice.

A checked box means the task's record in [task-status.json](testing/task-status.json)
is Pass: production implementation with available-Mac development verification.
It never means full course, platform or resource acceptance. An unchecked box may
still have verified slices; the text under each milestone says which.

### CM0 — Coverage, baseline and isolated feasibility

- [x] **CM0.a:** Freeze page-indexed coverage, requirement/test identities, authorization and preserved gates. Pass (11 December 2026): on 11 December 2026 every row's source basis, source-stated restriction, relation operand matrix and status reason were reconciled and are machine-checked, and on the user's decision of the same day the 15 course options that had no row were added as CM-258 to CM-272, so 272 rows are scheduled with page, task and fixture mappings ([verification](testing/core-modeling-cm0-a-reconciliation.md)). The Pass covers the register's coverage and traceability only: no row is implemented or accepted by it, and full course, platform and device acceptance stays Blocked.
- [x] **CM0.b:** Capture a fresh configure/build/CTest/static/ownership baseline and source identity. See [scoped baseline result](testing/artifacts/core-modeling/20261023T170331.720328Z/verification/baseline-scope.json); its later native activation failure is retained separately.
- [ ] **CM0.c:** Run isolated face/full-round fillet, multi-thickness shell, surface-termination, constrained-spline and guided-loft experiments against pinned libraries. Blocked: five narrow probes succeeded, the full-round fillet seed failed and general face blends are unproven.
- [x] **CM0.d:** Record successful and blocked capabilities, analytical invariants and nonproduction boundaries; schedule independent downstream work.
- [x] **CM0.e:** Validate coverage/evidence integrity and baseline preservation. Experiments do not certify production adapters.

### CM1 — Sketch primitives, relations and construction intent

- [ ] **CM1.a:** Define versioned curve/group/reference and relation contracts, with stable IDs and unchanged admission limits.
- [ ] **CM1.b:** Implement all rectangle/slot methods; ellipse/elliptical arc/parabola/spline geometry; broader planar relation adaptation and independent residual/rank checks.
- [x] **CM1.c:** Persist semantic groups and curve definitions; verify compatibility, identity checks, undo/reopen and failure-safe commits. Pass on the available Mac (11 December 2026, CM1-D): [decision](decisions/core-modeling-cm1-acceptance.md), [verification](testing/core-modeling-cm1-d-acceptance.md). Full acceptance remains Blocked.
- [ ] **CM1.d:** Add familiar native creation methods, live previews, dimension controls and relation selection; preserve all arc gestures.
- [ ] **CM1.e:** Verify each covered primitive/relation through exact solving, interaction, save/reopen and upstream edits; whole milestone stays open until all variants pass.

CM1.a, b, d and e remain **In progress**; CM1.c passes on the available Mac (CM1-D). Production slices have available-Mac verification:
five rectangle methods, four slot methods, exact ellipse/elliptical arc/parabola and
rational spline curves, broader planar relations and cross-sketch Pierce. See the
[execution record](testing/core-modeling.md) and the
[primitive decisions](decisions/core-modeling-cm1-primitives.md).

On 9 December 2026 a sketch that Convert Entities writes into became editable: drawn
geometry can relate to projected model edges and vertices, and the converted members
stay read-only. Coincident, Distance, Horizontal, Vertical, Concentric and Tangent to a
projected straight edge or vertex pass in the store and natively at five Cocoa scales,
including explicit repair after an upstream change. See the
[decision](decisions/core-modeling-cm1-model-edge-operands.md) and the
[verification](testing/core-modeling-cm1-model-edge-operands.md).

On 10 December 2026 a new conversion became version 3: a circular edge parallel to the
target sketch converts to a Circle or Arc with a Fixed centre and read-only generated
dimensions, which the canvas shows (a user decision; SOLIDWORKS shows none). Drawn
circles and arcs are Concentric and Coradial with it in the store, and natively at five
Cocoa scales. See the [decision](decisions/core-modeling-cm1-analytic-conversion.md) and
the [verification](testing/core-modeling-cm1-analytic-conversion.md).

Later on 10 December 2026 a new conversion became version 4: a circle in any other plane
and an ellipse convert to an Ellipse or EllipticalArc with a Fixed centre and focus and
read-only generated dimensions. The solver's spline gained derivatives, so a spline can
be tangent to fixed geometry such as a projected edge. A line Tangent to a projected
ellipse passes in the store and natively at five Cocoa scales; a drawn ellipse and a
drawn spline tangent to a projected edge, a line tangent to a projected spline, and
points aligned with a projected spline's control points pass in the store. See the
[decision](decisions/core-modeling-cm1-conic-conversion.md) and the
[verification](testing/core-modeling-cm1-conic-conversion.md).

Also on 10 December 2026, the spline cases passed natively at five Cocoa scales with no
production change: a drawn spline Curve tangent to a projected straight edge, a line Curve
tangent to a projected spline, points Horizontal and Vertical with its control points, and
a refused drag of a projected control point. See the
[verification](testing/core-modeling-cm1-spline-native.md).

On 11 December 2026, again with no production change, a drawn ellipse Tangent to a
projected straight edge passed natively, and so did upstream edits through the desktop:
Edit Sketch, Modify on a source-sketch dimension and Finish. With references following
upstream edits (pull request #10), a converted straight edge and vertex, a circular edge
with its generated Diameter, and a spline with its control points follow the edit with no
repair, and the drawn relations are solved again, at five Cocoa scales. See the
[verification](testing/core-modeling-cm1-a-native-ellipse-upstream.md).

Also on 11 December 2026, relation members and conversion sources can be picked in the
graphics area. On the sketch canvas, and in the 3D sketch overlay, Ctrl/Cmd- or
Shift-click adds an entity to the selection in click order, converted members included,
and a second such click removes it. The relation list then offers the same relations as
for list picks, and the click order sets the Curve tangent operands. In the 3D viewport,
Ctrl/Cmd- or Shift-click collects model edges (Edge filter) and vertices (new Vertex
filter). Edit supports then opens Convert Entities with them as exact sources: the
worker's `ModelingInputs` reply makes each pick an exact reference. Tangent now also
accepts a curve picked before the line. `cm1.picking_native` passes at five Cocoa
scales. See the [decision](decisions/core-modeling-cm1-picking.md) and the
[verification](testing/core-modeling-cm1-b-picking.md). Still open: the explicit repair
after an edit that changes the source topology, natively; converting a model edge picked
while editing a sketch; and per-variant acceptance.

On 11 December 2026 (CM1-C), the rows the user added from the CM0.a proposals,
CM-258 to CM-263, were implemented:
- **CM-258.** Horizontal and Vertical take one or more lines, two included, and
  centerlines.
- **Converted lines.** A projected edge, a datum plane seen edge-on, a datum axis and a
  line of another sketch act as a line once Convert Entities projects them. Planes and
  axes need a version 5 conversion (reader rank 23, `;conversion-v5=1`), which writes
  each trace as a read-only 100 mm Line. A relation needs drawn geometry that can move,
  so a selection of converted members only is refused, and so is a slanted converted
  line in Horizontal or Vertical.
- **CM-259 and CM-260.** Parallel, Perpendicular and Equal have native command tests,
  with centerlines and projected edges.
- **CM-261.** The PropertyManager lists the relations of the selection with their
  status, and offers Delete and Delete All. The new Display/Delete Relations command
  lists all relations of the sketch or those of the selection. Every deletion is one
  undoable draft edit.
- **CM-262.** The pop-up relation toolbar appears near the pointer once it rests after a
  canvas selection. It offers the relations the relation list enables, through the same
  check, and hides when the pointer moves away.
- **CM-263.** The Perimeter Circle tool makes a Circle through three clicks. A click on
  a point makes it Coincident, and a click on a line, circle or arc makes the circle
  Tangent to it. Three lines give the inscribed or escribed circle nearest the clicks.

`cm1.relation_rows` and `cm1.relation_rows_native` pass, the native test at five Cocoa
scales. See the [decision](decisions/core-modeling-cm1-relation-rows.md) and the
[verification](testing/core-modeling-cm1-c-relation-rows.md). The rows stay open for
per-variant acceptance and the cases the decision lists.

On 11 December 2026 (CM1-D) every CM1 register row recorded per-variant acceptance, and
`tools/check_core_modeling.py` enforces it. Of the 89 required operand and option cases,
77 pass on the available Mac with store and native evidence, 3 are partial, 5 store only,
1 native only and 3 not covered; 18 relation rows pass every case on the Mac. Full
acceptance stays Blocked on every row. Natively at five Cocoa scales: the explicit repair
after a topology change from the sketch draft (which found and fixed a disabled repair
button), depth, Suppress and Delete of a converted source, faces as conversion sources,
and Convert Entities while sketching. CM1.c is marked Pass on the available Mac; CM1.a, b,
d and e stay open because 12 cases do not pass. Silhouette edges stay open. See the
[decision](decisions/core-modeling-cm1-acceptance.md) and the
[verification](testing/core-modeling-cm1-d-acceptance.md).

### CM2 — Sketch editing

- [x] **CM2.a:** Define split/descendant identities and explicit affected-constraint disclosure. Pass on the available Mac (12 December 2026, CM2-C): [decision](decisions/core-modeling-cm2-course-acceptance.md), [verification](testing/core-modeling-cm2-c-course-acceptance.md). Full acceptance remains Blocked.
- [ ] **CM2.b:** Implement trim/extend modes, sketch fillet/chamfer, chain offsets/caps, mirrors/patterns and move/copy/rotate/scale, retaining associative construction intent.
- [x] **CM2.c:** Persist definitions/mappings and undo; ambiguous references require repair; no silent controlling-dimension deletion. Pass on the available Mac (12 December 2026, CM2-C): [decision](decisions/core-modeling-cm2-course-acceptance.md), [verification](testing/core-modeling-cm2-c-course-acceptance.md). Full acceptance remains Blocked.
- [ ] **CM2.d:** Add selection, live previews and operation-specific native controls.
- [x] **CM2.e:** Verify analytical geometry, constraint retention and transactional workflows, including documented unsupported offset cases. Pass on the available Mac (12 December 2026, CM2-D): [decision](decisions/core-modeling-cm2-d-open-cases.md), [verification](testing/core-modeling-cm2-d-fixes-open-cases.md). Full acceptance remains Blocked.

CM2.b and d remain **In progress**; CM2.a and CM2.c pass on the available Mac (CM2-C), and CM2.e passes on the available Mac (CM2-D). The [straight-line editing slice](testing/core-modeling.md#25-october-cm2--straight-line-trimextend-slice) has production implementation and available-Mac verification. Power trim, advanced curve boundaries, sketch fillet/chamfer, chain offsets, transforms and patterns are implemented in the engine; a [scoped repair](testing/core-modeling-cm2-editing-repair.md) of those operations passed all 97 enabled tests on 14 November 2026. That repair added no native edit controls and is not full CM2 acceptance. On 11 December 2026 (CM2-A) every engine operation got native Sketch tab and Tools > Sketch Tools controls in one PropertyManager, with canvas selection, worker previews, constraint disclosure and draft undo; `cm2.editing_native` passes at five Cocoa scales on the available Mac ([decision](decisions/core-modeling-cm2-native-controls.md), [verification](testing/core-modeling-cm2-a-native-controls.md)). On 11 December 2026 (CM2-B) the gaps CM2-A listed were closed: Instances to Skip for sketch patterns; pattern records that store their definition, so Edit Sketch Pattern reopens and changes an applied pattern (new manifest `;sketch-pattern-definitions=1`, reader rank 24); Keep constrained corners for line/line fillets; several corners filleted with one radius; offsets of converted face loops and edges; and dedicated command icons. `cm2.engine_gaps` and `cm2.engine_gaps_native` pass, the latter at five Cocoa scales on the available Mac ([decision](decisions/core-modeling-cm2-engine-gaps.md), [verification](testing/core-modeling-cm2-b-engine-gaps.md)). On 12 December 2026 (CM2-C) the T3 tutorials became the CM2 course corpus. `cm2.course_t3_native` builds T3 Tutorials 1–3 natively with nothing seeded and matches a kernel-free oracle (`tests/core_modeling/CourseT3.hpp`) exactly, with a 10 mm extrusion for the area. It also covers the trim methods the tutorials do not use, Corner on crossing lines, a circle offset, and spline/spline and spline/arc fillets, at five Cocoa scales. Rebuilding the tutorials needed four production changes: Trim to closest on circles and arcs; a trimmed circle or arc that loses only the picked part; Select chain in Offset Entities; and mirrors that share ends on the mirror line. Every CM2 register row now records per-variant acceptance, enforced by `tools/check_core_modeling.py`: 48 of 59 cases pass on the available Mac and 27 of 35 rows pass every case. Full acceptance is Blocked on every row. CM2.a and CM2.c pass on the available Mac. CM2.b, d and e stay open for the course behaviours not offered: the Power trim drag trace, Dynamic extend's fallback to the apparent intersection, mirroring while drawing, merging a line with its mirror, Display instance count, a face picked directly in Offset Entities and a chamfer of lines that do not intersect ([decision](decisions/core-modeling-cm2-course-acceptance.md), [verification](testing/core-modeling-cm2-c-course-acceptance.md)). The decision also records the deviations from the course. On 12 December 2026 (CM2-D) the two app bugs CM2-C recorded were fixed, each reproduced first by a failing test: Finish Sketch after a refused line edit preview, and a new dimension relation's label reading 0 until the solve. The open course cases were built: the Power trim drag trace and click and move, Trim to closest drag to extend, Dynamic extend to the apparent intersection of a chosen boundary out of reach, Display instance count, Dynamic Mirror while drawing, and a line ending square on the mirror line merged with its mirror. Power trim on a circle, Corner on arcs and a chamfer of lines that do not intersect got native cases. `cm2.open_cases` and `cm2.open_cases_native` pass, the latter at five Cocoa scales on the available Mac; 58 of 59 cases and 34 of 35 rows pass. A face picked directly in Offset Entities is not built: an offset that stays associated with the face's edges needs an Offset support kind the support model does not have. CM2.e passes on the available Mac; CM2.b and d stay In progress for that case ([decision](decisions/core-modeling-cm2-d-open-cases.md), [verification](testing/core-modeling-cm2-d-fixes-open-cases.md)).

### CM3 — Dimensions, inference and constrained dragging

- [ ] **CM3.a:** Define driving/reference dimensions, placements, expressions and centerline/path associations.
- [ ] **CM3.b:** Implement all dimension variants, proposed automatic relations, temporary drag targets and deterministic Fully Define proposals.
- [ ] **CM3.c:** Persist only confirmed relations and accepted dimensions; reference values never drive geometry.
- [ ] **CM3.d:** Add on-canvas unit-aware editor, preview/restore and visible inference guides.
- [ ] **CM3.e:** Replay two-point Horizontal, revolved-profile diameter and constant-path-length workflows; preserve last-valid drag preview on failure.

CM3 production implementation now covers the approved current planar interfaces:
identity-safe dimension editing, reversal/increments/drawing metadata, multi-target
ordinates, true path length, temporary constrained drag targets, confirmed
inference guides and deterministic Fully Define All/Selected proposals.
[Completion contracts](decisions/core-modeling-cm3-interactions.md) define schema 8,
worker ownership, confirmation and resource bounds. The
[execution record](testing/core-modeling-cm3-completion.md) preserves individual
red/green cycles and final verification status. CM3.a–e have **Pass** production
implementation and available-Mac development-build verification (all 76 enabled
tests, static checks and five native scales, with affected-test follow-up). Their
overall status remains **Blocked** for unrun full course/platform/device/installed/
resource acceptance. The task records are filed as Blocked for that reason, so the
boxes above stay unchecked although the implementation passes.
Earlier [dimension](decisions/core-modeling-cm3-dimensions.md) and
[associated-dimension](decisions/core-modeling-cm3-associated-dimensions.md)
contracts/evidence retain their original historical scope.

The separately authorized [Smart Dimension parity follow-up](superpowers/plans/2026-11-04-smart-dimension-parity.md)
tracks interaction/annotation gaps against the supplied T4/T5/T10 course pages in
its [acceptance matrix](research/smart-dimension-acceptance.json) and
[execution evidence](testing/smart-dimension-parity.md). Earlier CM3 mathematical
and editor verification does not establish persistent Smart Dimension selection,
pointer placement, conventional annotation graphics or marked-dimension drawing
import. Those requirements remain open until individually implemented and verified.
Task A is complete. Task B's persistent mode is implemented with focused tests and
five-scale native runs; its matrix rows are not yet closed. Tasks C–G are not
started. The authorized drawing slice is limited to the plan.

### CM4 — Datums and associative sketch support

- [x] **CM4.a:** Extend the dependency graph to support typed geometry references and reject cycles/order violations. Production structural implementation and available-Mac development-build verification: [CM4.a evidence](testing/core-modeling-cm4-a.md). This does not close CM4.b–e or whole-CM4 acceptance.
- [x] **CM4.b:** Implement described plane/axis modes, face attachment, Convert Entities and external sketch references. Exact engine/read-only worker implementation and available-Mac development verification: [CM4.b evidence](testing/core-modeling-cm4-b.md). Durable definitions/evolution/repair, native controls and full CM4 acceptance remain CM4.c–e.
- [x] **CM4.c:** Persist support definitions and unique reference evolution; require explicit missing/ambiguous repair. Production implementation and available-Mac development verification: [CM4.c evidence](testing/core-modeling-cm4-c.md). Native/workflow follow-ups are recorded below; full CM4 acceptance remains Blocked.
- [x] **CM4.d:** Add native datum selection/visibility and Normal To navigation. Production selection/display/navigation implementation and available-Mac development/native verification: [CM4.d evidence](testing/core-modeling-cm4-d.md). CM4.e adds the native authoring/workflow follow-up below; full acceptance remains Blocked.
- [x] **CM4.e:** Change upstream supports, rebuild descendants, repair, undo and reopen without freezing the former frame. Production native support authoring and available-Mac development/native workflow verification: [CM4.e evidence](testing/core-modeling-cm4-e.md). All 89 enabled CTests, 11 Clang analyses and 24 native workflow cases at five effective scales passed; full course/platform/device/resource acceptance remains Blocked.

### CM5 — Extrude/revolve, regions, thin features and draft

- [x] **CM5.a:** Define contour selections, independent start/end conditions, direction/depth and thickness/draft semantics. Production kernel-free versioned intent contracts and available-Mac development verification passed: [CM5.a evidence](testing/core-modeling-cm5-a.md). All 90 enabled CTests, pinned format, both changed-source Clang analyses and structural/source checks passed. Exact geometry, persistence, native tools and whole-workflow acceptance remain CM5.b–e.
- [x] **CM5.b:** Implement exact starts/extents, open cuts, thin extrude/revolve and standalone draft. Surface termination remains a geometric dependency, never a substituted fixed depth. Production exact engine and read-only worker preview have [available-Mac verification](testing/core-modeling-cm5-b.md): all 94 enabled CTests, nine changed-source Clang analyses, format, ownership and source checks passed. Documented draft/complex-geometry combination restrictions remain explicit; persistence, native controls and full course/platform/resource acceptance remain CM5.c–e.
- [x] **CM5.c:** Persist definitions, Boolean provenance and repair behavior. Production durable storage and explicit reference repair have [available-Mac verification](testing/core-modeling-cm5-c.md): all 97 enabled CTests, 12 changed-source Clang analyses, pinned format, ownership and structural checks passed. Sticky reader manifests, omitted-intent preservation and atomic candidate repair verified; earlier failed run and SQL binding diagnosis retained. Native authoring, manipulators and full course/platform/resource acceptance remain CM5.d–e.
- [x] **CM5.d:** Add native depth/thickness/draft manipulators and bounded exact previews. Production FeaturePanel modeling authoring, Viewport depth/draft manipulators, PreviewModelSupports display-mesh streaming, and 5-scale native verification passed: [CM5 review evidence](testing/core-modeling-cm5-review.md). All 98 enabled CTests, ten Clang analyses, and five effective scale runs passed. Physical Windows/Linux and 8 GB RAM memory stress tests deferred to post-development completion per user instruction.
- [x] **CM5.e:** Verify drafted 10 mm/15 mm example, thin profiles and reference-terminated features under upstream changes. Pass on the available Mac for the course scope: reopened on 6 December 2026 and closed on 9 December 2026; pull request #8 merged it after hosted CI passed. The earlier `workflow_contracts_cm5.cpp` cases are rectangle/box stand-ins with course parameters, not the course profiles ([CM5 review evidence](testing/core-modeling-cm5-review.md)). The actual T5 Tutorial 1 profile with Direction 1 = 10 mm at 35° inward and Direction 2 = 15 mm now builds through a new swept-draft production path and matches a kernel-free oracle in volume and cross-sections: [CM5.e course evidence](testing/core-modeling-cm5-e-course.md), [decision](decisions/core-modeling-cm5-drafted-sections.md). The course fixtures (e.1) are complete for every dimensioned course example: T5 Tutorials 1–3 (`cm5.course_t5`) and the T6 selected contours, sketch reuse and open-cut sides (`cm5.course_t6`). Open thin, thin revolve and standalone draft have no dimensioned course example. They are covered by generated course-like examples (`cm5.course_generated`, not course acceptance), which found and fixed an engine defect in OneDirection open thin on multi-segment chains. The course features are replayed natively on seeded course sketches at five Cocoa scales (e.2, [evidence](testing/core-modeling-cm5-e2-native-course.md)). That replay found and fixed a Boolean history-order defect that made Accept refuse the course draft. Upstream and failure mutations (e.3) now run on the course models, not the earlier rectangle stand-in: sketch dimensions, datum offset and angle, start offset, body stage, revolve axis, missing and split references with explicit repair, wrong targets, thin offset collapse and invalid solids pass through the project store (`cm5.course_mutations`), and one edit, cancel, worker restart and reopen sequence passes natively at five Cocoa scales ([evidence](testing/core-modeling-cm5-e3-course-mutations.md)). That work found and fixed a model defect: a planar sketch could not be attached to a face of a modeling intent. It also recorded open limits: a reference-ended direction on the T5 Tutorial 1 profile is refused by the 256 KiB topology-history admission, the supports of the reference-ended cases are generated and not course steps, and the other mutation scenarios are not replayed natively. On 9 December 2026 the five course models were built natively with nothing seeded: every sketch is drawn on the canvas, related, dimensioned and solved to fully defined, and the features are built from it (`cm5.drawn_courses`, five Cocoa scales, synthetic input; [evidence](testing/core-modeling-cm5-e-native-course-sketches.md)). That needed two desktop changes (the support editor offers a modeling intent's faces; the arc tools join an arc end to a point it is placed on) and recorded twelve deviations from the course, among them that Convert Entities cannot share a sketch with drawn lines, that face edges cannot be referenced from a sketch and that Sketch Fillet is not offered by the desktop. The same day the fourteen coverage rows that had no accepted native build got one (`cm5.course_rows`, five Cocoa scales, synthetic input; [evidence](testing/core-modeling-cm5-e-coverage-rows.md)): thirteen on a course sketch or a course body and one, open thin, on a generated example. The course performs none of these variants, so each is one changed setting of a course feature or one feature added to a course body, with an exact measurement, undo, redo, one upstream change or refused setting, save and reopen. The page-indexed register now states the implementation, engine, storage, native and full-acceptance outcome of each of the 29 rows (e.5). Three stated requirements did not hold as written; the user decided them the same day ([decision](decisions/core-modeling-cm5-upstream-follow.md)). A feature that references a body face, edge or vertex now follows an upstream change that keeps the referenced result's topology, and is otherwise refused until the reference is replaced explicitly ([verification](testing/core-modeling-cm5-upstream-follow.md)). A zero start offset is accepted and an over-thick open thin wall is built trimmed, not refused; both are intended, and the matrix is corrected. Full acceptance stays Blocked: physical Windows/Linux, the 8 GB baseline, devices and installed builds.

### CM6 — Holes, ribs, repetition and treatments

- [x] **CM6.a:** Versioned hole, thread, rib, repetition and treatment contracts are implemented. Dataset version metadata and sorted radius laws have scoped contract coverage; unversioned legacy catalog values remain readable without inventing a version. See [review repairs](testing/core-modeling-cm6-review.md).
- [x] **CM6.b:** Supported exact adapters are implemented and reviewed: shared extent/publication validation, stable instance identities, bounded ribs, closed-face repetition, and explicit failure for unresolved operands. Catalog data remains Blocked per R2. On 12 December 2026 (CM8-6-A) a Module-0 experiment (`cm6.blend_experiment`) found OCCT's edge fillet cannot build an exact full round, and an exact constructive full round (prismatic ribs) and the face fillet of adjacent face sets were promoted, with feature-pattern Instances to Skip; general face-set blends and hold lines remain Blocked (R1) ([decision](decisions/core-modeling-cm8-cm6-restrictions.md), [verification](testing/core-modeling-cm8-cm6-restrictions.md)).
- [x] **CM6.c:** CM6 manifest/persistence, deterministic replay, metadata retention, save/reopen, undo/redo and explicit reference repair have scoped storage coverage. Cosmetic threads remain display metadata, never helical solids. See [review repairs](testing/core-modeling-cm6-review.md).
- [x] **CM6.d:** Native controls support the verified subset, including position selection, radius tables, closed-face repetition seeds, typed operands and exact previews. Unsupported choices are disabled with diagnostics. Scoped native authoring verified at five effective scales (100–200% DPR).
- [x] **CM6.e:** Independent analytical and worker-backed native regressions, upstream mutations, save/reopen, and course workflows are recorded in [review evidence](testing/core-modeling-cm6-review.md). Full platform/device/resource acceptance remains open.

### CM7 — Spatial sketches and derived curves

- [x] **CM7.a:** Define spatial curve entities, branch references and plane/axis/dimension constraints. Production kernel-free versioned intent contracts and available-Mac development verification passed: [CM7 review evidence](testing/core-modeling-cm7-review.md).
- [x] **CM7.b:** Implement a separate Eigen 3D constraint adapter, projected/composite curves and helix/spiral definitions; retain planar PlaneGCS. Production exact engine and read-only worker preview verified: [CM7 review evidence](testing/core-modeling-cm7-review.md).
- [x] **CM7.c:** Persist spatial IDs, endpoints and tangent frames for downstream supports. Production durable SQLite persistence, atomic multi-collection support and reference repair verified: [CM7 review evidence](testing/core-modeling-cm7-review.md).
- [x] **CM7.d:** Add active-plane switching, spatial inference and explicit projection-branch selection. Production native 3D sketch mode, Tab plane cycling, and 5-scale native verification (100–200% DPR) passed: [CM7 review evidence](testing/core-modeling-cm7-review.md).
- [x] **CM7.e:** Verify projected paths/chair frame, conflicts, ambiguous projections and discontinuities. All course workflows, 107/107 enabled CTests, and native rendering verified: [CM7 review evidence](testing/core-modeling-cm7-review.md). Full course/platform/resource acceptance remains Blocked.

### CM8 — Shell, sweep and loft

- [x] **CM8.a:** Define solid/surface outputs, thickness/guide/section/connector and corner-transition contracts. Production kernel-free versioned intent contracts and available-Mac development verification passed: [CM8 review evidence](testing/core-modeling-cm8-review.md).
- [x] **CM8.b:** Implement OCCT shell/offset, pipe-shell sweep/centerline adapters and ordinary through-section lofts. Exact worker preview covers the supported combinations: [CM8 review evidence](testing/core-modeling-cm8-review.md).
- [x] **CM8.c:** Persist correspondence and topology history; invalid computations preserve accepted state. Production durable SQLite persistence, atomic multi-collection support and reference repair verified: [CM8 review evidence](testing/core-modeling-cm8-review.md).
- [x] **CM8.d:** Add native section/guide/connector selection and preview controls; no silent path smoothing. Production native Shell, Sweep, and Loft panels, connector handles, and 5-scale native verification (100–200% DPR) passed: [CM8 review evidence](testing/core-modeling-cm8-review.md).
- [x] **CM8.e:** Verify shell, pipe, chair frame, impeller and multisection loft workflows, including edits and invalid geometry. All course workflows, enabled CTests, and native rendering verified: [CM8 review evidence](testing/core-modeling-cm8-review.md). Full course/platform/resource acceptance remains Blocked.

The CM8 review repair makes unsupported combinations explicit. On 12 December
2026 (CM8-6-A) the five restrictions it listed were lifted on the available Mac:
sweeps take two or more guide curves (profile mapped onto the guides, refined until
every guide lies on the result within 1e-3 mm; non-affine guide sets are refused),
lofts take several guides and several connectors, the start and end constraints take
Normal to profile or Direction vector with Reverse and a tangent length (Tangent to
face stays unsupported), and sections may have inner loops (outer and hole loops lofted
separately). Centerline lofts still take one guide and no end constraint or connector.
Tangent lengths and direction vectors need the `;cm8-cm6-options=1` manifest (reader
rank 26). Failed thin-wall construction preserves the accepted revision
([decision](decisions/core-modeling-cm8-cm6-restrictions.md), [verification](testing/core-modeling-cm8-cm6-restrictions.md)).

### CM9 — Catalogs, material/evaluation and model display

- [ ] **CM9.a:** Freeze broad standards/material coverage and verify redistribution rights; missing data blocks its own gate while independent coding continues.
- [ ] **CM9.b:** Implement offline catalog/custom entries, material properties, exact mass/inertia/section measurements and model display styles/section views.
- [ ] **CM9.c:** Persist dataset version and resolved values; catalog updates never rewrite accepted model meaning. Store appearance and named modeling sections separately from solid geometry.
- [ ] **CM9.d:** Add search/favorites/custom libraries, evaluation results, appearance selection and section manipulators.
- [ ] **CM9.e:** Verify all catalog families and model scopes; broad coverage, not a few sample entries, is required. Do not copy proprietary libraries or invent dimensions.

CM9.a–e remain **In progress**. Production implementation and available-Mac
development verification passed on 22 November 2026 (all 120 enabled tests,
twelve Clang analyses and five native scales): materials, exact mass and section
properties, appearance overrides, display modes, named section views and catalog
hole sizing. See [CM9 review evidence](testing/core-modeling-cm9-review.md) and
the [contracts](decisions/core-modeling-cm9-contracts.md). Two gates keep the
milestone open:

- **CM9.a:** the [catalog register](research/core-modeling-catalog-sources.md) is
  frozen and lists each dataset as Permitted. No independent check of redistribution
  rights, or of the bundled values against the cited standards, is recorded.
- **CM9.e:** the bundled hole catalog resolves only M5, M6, M8, 1/4-20 and
  1/4-18 NPT, and most standards have M8 only. The register lists full size ranges
  that the code does not hold. Broad coverage is not met.

On 12 December 2026 (CM9-A) the catalog breadth gap was closed on the available Mac and
the gate re-checked. The builtin-2 catalog, generated from
`src/features/hole-catalog-builtin-2.json` by `tools/hole_catalog.py` (which also checks
table consistency, `ctest cm9.catalog_tables`), covers every standard and hole type the
Hole Wizard offers: ISO metric clearance M1.6–M42 in three fits, coarse and fine tapped
holes to M42x3.0, ISO 4762 counterbores M3–M24, ISO 10642 and DIN 7991 countersinks,
button heads, UNC/UNF #0–1 in, ASME B18.3 counterbores, B18.6.3 countersinks and NPT
1/8–2 in, each table citing its sources; unsourceable sizes are left out and listed.
builtin-1 stays frozen for existing projects; a Hole names its catalog in its sizing
`version`, newer catalogs are refused, and builtin-2 holes need the new
`;hole-catalog-v2=1` manifest (reader rank 25). The cosmetic thread type now selects a
thread size table (CM-272). The redistribution and value-verification gate (R2) is
**not** closed: the re-check found the November "Permitted" entries unsupported and records
the questions for the user's or a lawyer's decision. CM9.a–e stay In progress
([decision](decisions/core-modeling-cm9-a-catalog-breadth.md),
[verification](testing/core-modeling-cm9-a-catalog-breadth.md)).

## Verification and release

For every slice: analytical/independent geometry checks; stable IDs; edits and
dependency changes; save/reopen/portable copy; undo/redo; failed/canceled/duplicate
commands; stale responses; worker restart and interrupted commit. Native checks
cover keyboard and pointer workflows, units and 100–200% effective scaling.
Use marked disposable roots; never attach a test to a user project or recovery.

Preserve frozen B0–B6 and add independent course fixtures. Measure bounded
previews/caches and repeated edit/undo/redo after trimming. Existing SRS latency,
resource and exactness targets are unchanged. Unavailable platform/device tests
remain Blocked. Final Module 11/12 work needed subsequent scope authorization and
was not started by this extension; both were authorized later and have their own
evidence. No full milestone or course percentage may
be inferred from passing experiments, buttons or partial implementations.
