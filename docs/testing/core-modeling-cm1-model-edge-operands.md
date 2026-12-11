# CM1 — Relations to projected model edges and vertices: verification

Date: 9 December 2026. Branch: `review/cm1-model-edge-operands-20261209`, from `ea4168b`,
the head of pull request #8, which `main` merged at `6af1a9e`. Platform: the available Mac only (Apple Silicon,
macOS 27.2.1, Qt 6.10, OCCT 7.9). Windows, Linux, the physical 8 GB baseline and the
deferred gates 6.1b, 6.4c and 7.4c remain Blocked and were not run.

The behaviour and storage are described in the
[decision](../decisions/core-modeling-cm1-model-edge-operands.md). Artifacts are in
[artifacts/core-modeling/cm1-model-edge-operands-20261209](artifacts/core-modeling/cm1-model-edge-operands-20261209/).

## Status

| Kind | Outcome |
|---|---|
| Experiments | None; no Module 0 shortcut. |
| Production implementation | Done for the slice below: editable converted sketches with read-only members, slot identities, member copies, reader rank 20. |
| Native verification | Pass on the available Mac at five Cocoa scales, synthetic Qt input. |
| Full acceptance | Blocked: the [limits](#limits) below, and the platform, device and resource gates. The eight register rows stay Blocked. |

## What was tested

**Store test, `cm1.model_edge_operands`** (`tests/core_modeling/model_edge_operands.cpp`).
A 40 × 30 × 10 mm box. Convert Entities projects the top front edge and the vertex
(0, 30, 10) into a sketch 0.02 mm above the base, with slot identity. The test then draws
into that sketch:

- a point Coincident with the projected edge, at Distance 50 mm from the projected
  vertex, and Vertical to a second point that is Horizontal with the vertex;
- a circle Concentric with the projected vertex, radius 5 mm;
- an arc Tangent to the projected edge, radius 4 mm;
- a point Vertical with the vertex and Horizontal with the arc's centre.

It solves and checks every position against a closed form: the point on the edge is at
x = √(50² − h²) for vertex height h. It then checks:

- moving the vertex, deleting the edge and removing a member's Fixed relation are each
  refused with `UnsupportedOperation`;
- a copy that its conversion does not declare is refused with `InvalidInput`;
- undo and redo;
- widening the box to 50 mm makes the conversion `ReferenceMissing`; repairing slot 0
  gives a 50 mm edge and the solved geometry for the new vertex;
- deepening the box to 35 mm is refused until slot 1 is repaired; the geometry then
  follows the vertex (h = 35 mm) and the member identities are unchanged;
- save and reopen; the manifest ends with `;conversion-v2=1`; the same file with an
  older manifest is refused with `IncompatibleSchema`;
- the conversion's version 2 map round-trips unchanged.

**Native test, `cm1.model_edge_native`** (`tests/core_modeling/model_edge_native.cpp`).
Through the desktop with synthetic input:

1. Draw the 40 × 30 rectangle on the canvas, relate and dimension it to fully defined,
   and extrude 10 mm; the volume is measured.
2. In the Support editor, Convert Entities into a new sketch: add an Edge source and a
   Vertex source, choose the top front edge and the vertex (0, 30, 10) from the exact
   candidates, preview and apply. The stored conversion has slot identity.
3. Open the converted sketch. Draw a line, two circles and a point. Apply, through the
   entity list: Coincident with the projected edge, Distance 50 mm to the projected
   vertex, Horizontal and Vertical to it, a circle Concentric with it, and a circle
   Tangent to the projected edge. The sketch solves fully defined, with each position
   checked: (40, 0), (40, 30), ring centre (0, 30), (40, 4), (0, 4).
4. Deleting the projected vertex is refused with the read-only message.
5. Cancel, then save, close and reopen; the volume and the sketches are unchanged.

**Changed existing test, `cm4.workflow_contracts`.** It asserted that a converted
sketch cannot be opened for editing, which is the rule this work changes. It now
asserts that the sketch opens, that every entity in it is a read-only converted member,
and that cancelling leaves the revision unchanged.

## Results

| Check | Result |
|---|---|
| Full suite, `ctest --preset macos-debug -j2` | 138 of 140 enabled passed (728 s). The two failures are explained below. |
| `cm4.workflow_contracts` after the test change | Pass (37 s) |
| `cm0.coverage` after this document was added | Pass |
| `cm1.model_edge_operands` | Pass (1.9 s in the suite) |
| `cm1.model_edge_native`, offscreen in the suite | Pass (4.4 s) |
| `cm1_model_edge_native`, Cocoa at 100, 125, 150, 175, 200 % | 3 of 3 at each scale; the test checks the expected device pixel ratio |
| Clang static analysis of the 10 changed or new sources | No findings |
| Format, architecture, core-modeling, isolation, source and specification checks | Pass |
| Falsification (two deliberate source changes) | Both caught; see below |

The two failures in the full run:

- `cm0.coverage`: the register already cited this document, which had not been written.
  It passes now.
- `cm4.workflow_contracts`: the old read-only assertion described above. The test was
  updated, rebuilt and passed. The full suite was not rerun after that test change; the
  three affected tests were rerun on their own (`ctest-rerun.txt`).

Hosted CI runs on the pull request; its result is not recorded here.

### Falsification

Run on 9 December 2026 on the store test, each followed by restoring the source and
rebuilding. Both restored builds passed.

1. `src/model/SupportEditing.cpp`: the check that a converted member is unchanged was
   replaced with `true`. The test failed: `Expected UnsupportedOperation, got :`.
2. `src/geometry/occt/Convert.cpp`: the `slot/<n>` source key was removed, so members
   are named by geometry again. The test failed at the repair: `Generated member changed
   or is missing; repair its reference explicitly`.

## Coverage register

Rows CM-017, 018, 019, 022, 023, 029, 033 and 034 gain a `projected_operand_results`
entry stating which operand cases pass and which have no case. Their status stays
Blocked.

## Limits

- A circular edge converts to an exact rational B-spline, not a circle or arc. So there
  is no case of Concentric or Coradial with a circular edge (CM-022, CM-023) or of an
  Arc operand.
- Spline and ellipse tangency to a projected edge (CM-033, CM-034) are not exercised.
- A relation did not follow an upstream change until the conversion's source was
  repaired explicitly. Since 9 December 2026 the source follows an upstream edit that
  keeps the source result's topology; `cm1.model_edge_operands` now accepts the wider
  box by following ([verification](core-modeling-cm5-upstream-follow.md)). Other edits
  still need the explicit repair.
- Members are picked from the PropertyManager's entity list, not on the canvas or in the
  viewport. The repair is exercised through the store, not natively.
- The CM5.e course test was not changed. It still draws the R28 arc and the construction
  lines that stand in for face edges (deviations 3 and 4).

## Not run

- Windows and Linux native sessions, macOS x86_64, the physical 8 GB baseline, input
  devices and assistive technology, and the deferred gates 6.1b, 6.4c and 7.4c. All
  remain Blocked.
- A person at the mouse. All input is synthetic Qt widget input.

Superseded in part on 10 December 2026: a new conversion keeps a parallel circular edge
as a Circle or Arc, so Concentric and Coradial with it have cases. See
[core-modeling-cm1-analytic-conversion.md](core-modeling-cm1-analytic-conversion.md).
