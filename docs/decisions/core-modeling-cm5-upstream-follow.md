# CM5: references follow an upstream edit, and two CM5.e findings accepted

Status: production implementation, verified on the available Mac on 9 December 2026.
Windows, Linux, the physical 8 GB baseline and a person at the mouse are not covered.
Evidence: [verification record](../testing/core-modeling-cm5-upstream-follow.md).

On 9 December 2026 the user decided the three requirements that CM5.e found not to hold
([coverage rows evidence](../testing/core-modeling-cm5-e-coverage-rows.md#where-the-product-differs-from-the-stated-requirement)):

1. References to a body face, edge or vertex must follow an upstream change. This was
   a defect and is repaired here.
2. A zero start offset is accepted. The matrix was wrong; the behaviour stays.
3. An over-thick open thin wall is built as the true, trimmed thick wall and is not
   refused. The matrix was wrong; the behaviour stays.

## 1. Following an upstream edit

### Problem

A face, edge or vertex reference stores a token computed from its geometry: a face's
surface type, centroid and area; an edge's sample points; a vertex's position. Editing an
earlier feature (the T6 Tutorial 2 base's Mid Plane 100 → 120, or the 40 wide upright
made 50 wide) changes that geometry. The token is then gone from the rebuilt result, and
nothing mapped the old token to the new one: Boolean history only records what one
operation did to its own inputs. The edit was refused with `ReferenceMissing: Source
topology is missing; choose a replacement explicitly` until the user replaced the
reference by hand. A Surface or Vertex start, an Up To Vertex, Up To Surface or Offset
From Surface end, a draft, shell or hole face, a sketch on a face and a converted model
edge all behaved this way.

### Behaviour

When a token is missing from the current result of the feature it names, the worker
compares that feature's result in the accepted model with its result in the edited
model, and follows the reference only if the match is unique.

- **Same topology.** Both results must have the same numbers of faces, edges and
  vertices.
- **Labels.** Faces are labelled by surface type and, for planes, by their outward
  normal; for cylinders and cones, by their axis direction. Edges are labelled by curve
  type and, for lines, by direction. Vertices have no label.
- **Refinement.** The labels are refined together over both face–edge–vertex incidence
  graphs until the number of distinct labels stops growing.
- **Unique match.** Both results must have the same count of every refined label, and
  the referenced shape's label must occur exactly once. The reference then follows to
  the one shape with that label in the edited result. Its state is `Followed`.
- **One retry.** If the counts differ only because directions changed (a draft angle
  edit, for example), one retry uses the type labels alone.
- **Otherwise nothing is guessed.** A change of topology, a symmetry that leaves two
  shapes alike, or a label count that differs leaves the state `Missing`. The edit is
  then refused as before, until the reference is replaced explicitly.

The accepted model is rebuilt only when a token is missing, so an ordinary edit costs
nothing more. Preview, Accept and the reference inspection all use the accepted model,
so the panel reports `Followed` and the face it follows to, and still offers every face
for an explicit choice.

At Accept the store replaces each followed token in the stored model and intents with
the token it followed to, then rebuilds once more from the stored model alone. The
stored model therefore resolves directly. Undo, redo, recovery, save and reopen need
no accepted model. A followed edit is one revision. The explicit repair commands
(`ResolveModelingReference`, `ResolveSupportReference`) are unchanged.

### What following does not do

- It follows a shape of the same feature's result, matched by structure and direction,
  not by how the feature made it. By this rule, if an edit reverses an extrusion, the
  end face that was on top (+Z) would follow to the face that is now on top, which is
  the start face. This case is not tested.
- A followed reference keeps its role. A sketch on a followed face keeps its place on
  the face's own frame, so geometry drawn near an edge of the face does not move with
  that edge. In CM5.e.3, after the T6 Tutorial 2 base grows 100 → 120, the open cut
  sketched on the right face no longer crosses the part, and the cut is refused for that
  reason (`Open cut endpoints must reach outside the target projection`).
- Legacy features (the module-4 fillet and chamfer edge lists) keep their own candidate
  repair and are not changed.

### Alternatives not taken

- **Naming by construction history** (for example "side face from sketch line L",
  "end cap of feature F"). This is more precise across topology changes, but every
  feature adapter would have to record it. It can be added later as a first matcher
  ahead of this one.
- **Nearest geometry.** Choosing the closest face of the same type would follow some
  edits silently to the wrong face. It is not used.

## 2. Zero start offset

The coverage matrix (CM-123) said "zero offset rejected". The intent contract accepts
any start offset from −1000 to 1000 m. An offset of 0 builds the same body as a start on
the sketch plane, so the value is harmless and is not refused. The matrix now states
this.

## 3. Over-thick open thin wall

The coverage matrix (CM-142) said "self-intersecting offset ribbon rejected". The engine
never builds a self-intersecting ribbon. Where the two offsets of an open chain cross,
the inner side is trimmed and the result is the true thick wall. The native slot checks
it against a hand-built nine-point polygon (803566.017 mm³ for a 50 mm wall). The
matrix now states this. A wall that breaks a closed profile or a revolve section apart
is still refused with `InvalidGeometry`, as before.
