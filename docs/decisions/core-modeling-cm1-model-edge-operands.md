# CM1 — Relations to projected model edges and vertices

9 December 2026. Branch `review/cm1-model-edge-operands-20261209`, from `main` after pull
request #8. It is the first open item of the project's remaining work list: the CM1
"projected model-edge and external-vertex operands". The coverage register blocked
eight relation rows on these operand cases until the CM4 source and repair adapters
existed (CM-017, 018, 019, 022, 023, 029, 033, 034). Preserve deferred
6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB baseline.

## Problem

A sketch could hold a model edge or vertex only through Convert Entities, and a sketch
that received converted geometry was read-only as a whole. `editSupportedSketches`
refused any edit to it. Drawn geometry could not share the sketch with the projection,
so no relation could use a projected edge or vertex as an operand. The CM5.e course
records list this as two deviations: face edges cannot be referenced from a sketch, and
Convert Entities makes a read-only sketch of its own.

A second problem: the identity of a converted member came from the geometry of its
source edge (`topologyToken`). When the source was repaired after an upstream change,
every member got a new identity, so a relation to it could not survive the repair.

## Behaviour

- A sketch that Convert Entities writes into can be edited. Drawn geometry, relations
  and dimensions may join the converted members.
- The converted members stay read-only. They cannot be moved, changed or deleted, and
  neither can the Fixed relations that hold them. The desktop says so when you try. The
  model layer refuses such an edit with `UnsupportedOperation` whatever the client
  does.
- Any relation that accepts a point, line or curve accepts a converted member. The
  member is fixed, so the drawn operand moves to satisfy it. Tested: a point Coincident
  with a projected edge; Distance, Horizontal and Vertical to a projected vertex; a
  circle Concentric with a projected vertex; an arc (store test) and a circle (native
  test) Tangent to a projected edge.
- After an upstream change the rebuild refuses the conversion with `ReferenceMissing`
  until its source is replaced explicitly. This is the CM4 repair contract, the same as
  for datums and attachments. With slot identities, see below, the members keep their
  identities through the repair. The relations then hold on the new projection: the
  drawn geometry follows the repaired vertex.

## Storage

Two optional fields make a conversion version 2:

- `identity: "Slot"`. An edge, curve, vertex or point source's members are named by
  the source's slot (`slot/<n>`), not by the source's geometry, so they keep their
  identities when the source is replaced. A face source still names its boundary edges
  by their geometry, because a face has no stable edge order. New conversions made in
  the Support editor use slot identity; existing ones keep theirs.
- `copies: true`. The target sketch keeps a copy of each converted member and of its
  Fixed relation. A relation in a stored sketch may only name entities that sketch
  holds, so the copies keep the stored sketch valid on its own. The rebuild replaces
  each copy with the current projection. A copy is accepted only if its conversion
  declares it in `members` and has `copies` set; otherwise the rebuild refuses with
  `InvalidInput`. A declared member that the projection no longer produces is refused
  with `ReferenceMissing`, as before, so a stale copy is never kept silently.

The first edit of a converted sketch sets `copies` and declares every generated member.
If more than one conversion writes into the sketch and one of them has not declared its
members, the edit asks for a preview of the conversions first.

The project reader requirement is rank 20, `;conversion-v2=1`. A file with a version 2
conversion and an older manifest is refused with `IncompatibleSchema`; an older reader
cannot open it. A version 1 conversion is read and written unchanged.

The evaluation plan accepts a declared member that the sketch also holds when the roles
agree (Point or Curve); the identity admission in the support rebuild skips the declared
copies.

## Not done

- A circular edge is converted to an exact rational B-spline, not to a circle or arc.
  Concentric and Coradial with a circular edge (CM-022, CM-023) and Arc operands
  therefore have no case yet. Making circular projections analytic changes the
  members of existing conversions and needs its own versioned step.
- Spline and ellipse tangency to a projected edge (CM-033, CM-034) are not exercised.
- A relation did not follow an upstream change without the explicit repair. Since
  9 December 2026 the conversion's edge or vertex source follows an upstream edit that
  keeps the source result's topology
  ([decision](core-modeling-cm5-upstream-follow.md)); other edits still need the
  explicit repair.
- In the native workflow, members are picked from the PropertyManager's entity list,
  not on the canvas or in the viewport, and the repair is not driven natively.

Superseded in part on 10 December 2026: a new conversion keeps a parallel circular edge
as a Circle or Arc, so Concentric and Coradial with it have cases. See
[core-modeling-cm1-analytic-conversion.md](core-modeling-cm1-analytic-conversion.md).
