# CM2 — Engine gaps: Instances to Skip, editable sketch patterns, kept corners, offsets of converted geometry

11 December 2026. Branch `review/cm2-b-engine-gaps-20261212`, from `main` at `cd00d96`
(after pull request #19 merged). Preserve the deferred gates 6.1b/6.4c/7.4c, worker
ownership of exact geometry and the physical 8 GB baseline. The course corpus and
per-variant acceptance of the CM2 rows are left for CM2-C.

## Problem

CM2-A gave every engine operation native controls, and listed what the engine could not do:

- Sketch patterns created every instance. T3 Figure 3-10 (p. 14) and T7 p. 19 skip
  instances (CM-265).
- An applied pattern could not be reopened. Its parameters were not stored, only the
  instance ids (CM-069).
- Sketch Fillet removed every relation and dimension to the corner. T3 p. 24's "Keep
  constrained corners" keeps the corner as a virtual sharp.
- Several corners could not be filleted with one radius (CM-048), and line/arc, arc/arc and
  spline fillets, the chamfer constraint disclosure (CM-057) and offsets of projected
  edges and faces (CM-065) had no native case.
- The eleven CM2 commands used the registry's generic sketch icon.

## Decision

**1. A sketch pattern stores its definition with its instances.** A Linear or Circular
pattern's edit record gains an optional `definition`:

```
{version: 1, entities: [seed ids], parameters: {...}, skip: [indices],
 instances: [{index, members: [ids]}]}
```

The parameters are stored normalized, with every default resolved. Linear patterns store
`count1`, `count2`, `spacing1`, `spacing2`, `angle1` and `angle2`. Circular patterns store
`count`, `angle`, `center_x`, `center_y` and `equal_spacing`, plus `spacing` when it is
unequal. Instance index 0 is the seed. A linear index is `i * count2 + j`; a circular index
is `k`. `instances` lists every surviving instance, with its members in seed order, and
the record's `descendants` are exactly those members.

`validateEditHistory` checks the definition strictly:

- only the two pattern modes may carry one, and only definition version 1;
- seeds are distinct ids, at most 64;
- parameter keys come from the mode's list and every required key is present;
- numbers are finite and within ±1000;
- skips and instance indices are in range, distinct and never the seed;
- every member is an edit descendant, used once, and every descendant is a member.

**2. Instances to Skip.** A pattern request takes `skip`: whole indices, distinct, not
0 and below the total. At least one instance must remain besides the seed. Skipped
instances are not created and are recorded in the definition.

**3. Edit pattern.** A new request mode, `{mode: "Edit pattern", edit: <record id>,
...parameters, skip}`, reopens a stored definition. The given parameters are merged
over the stored ones, and `skip` replaces the stored skip when it is sent. The record
keeps its id and its place in the history.

- **Instances that survive keep their identity.** An instance whose index survives, and
  whose members still exist with the seed kinds, is moved in place: its points, radius,
  start and sweep are set from the seed. Relations and dimensions to it stay.
- **New indices get new instances.**
- **Removed instances are disclosed.** Instances that are now skipped or beyond the new
  counts are removed, with their orphan points. The relations to them go through the
  existing constraint disclosure, so the user confirms before Apply.

The pattern follows its seed's current geometry. The edit is refused when:

- the record has no definition (an older record);
- a later edit used one of its instances;
- a seed no longer exists.

**4. Versioning.** A record with a definition needs a new store manifest,
`;sketch-pattern-definitions=1`, at reader rank 24. `sketchRequirement` returns 24 for any
map with `mode`, `descendants` and `definition`. The manifest follows the pattern of
`;conversion-v5=1`:

- every manifest list includes it, and the apply chain writes it;
- import and migration recognize it;
- an older reader refuses such a project with `IncompatibleSchema` instead of dropping
  definitions.

The sketch schema version is unchanged. Sketch versions 2–8 double as reader ranks, so a
sketch version 9 would collide with the support model's rank 9. Projects without pattern
definitions keep their older manifest.

**5. Keep constrained corners.** Sketch Fillet takes `keep_corner`. The corner point
stays as a construction point, held on both lines by an `Intersection` relation: a
virtual sharp. Relations and dimensions that reference only the corner are not removed.
If no point lies at the corner, as when two lines cross, a new construction point is
created there.

The option needs two line operands. An arc operand would need a point-on-circle relation
off the trimmed arc, which the solver refuses ("Point lies outside the selected curve
trim"). It is refused with a reason.

**6. Several corners, one radius.** A Sketch Fillet whose selection is several corner
points fillets each corner in turn with the same radius. Every later fillet arc is related
`Equal` to the first, so one radius drives them all. This is T3 p. 25's "Dimension each
fillet" cleared. Each corner keeps its own edit record and disclosure.

**7. Offsets of converted geometry.** Converted members are ordinary sketch curves with
generated `Fixed` relations, so Offset Entities already accepted them. Two things were
missing:

- **A face's outer loop is converted first.** It is converted with Convert Entities, the
  CM1-D face source, and then offset as one chain.
- **A chain picked in any order now offsets.** The PropertyManager lists picks in sketch
  order, so `previewOffset` walks a chain that is not already connected into its connected
  order from the first pick. A chain with a gap is still refused.

SOLIDWORKS's "Offset on Surface" offsets edges along a model face in 3D: a 3D-sketch and
surface tool. T3 p. 32 covers only the 2D Offset Entities of sketch geometry and model
edges. It does not fit this row and is not implemented. In SOLIDWORKS, a face picked
directly in Offset Entities offsets its edges in one step. Here it takes two, Convert
Entities and then Offset Entities, recorded as a deviation.

**8. The UI.** Everything else stays in the worker.

- **Instances to Skip.** The Sketch Pattern PropertyManager lists every instance but the
  seed, as SOLIDWORKS numbers them: (i, j) for a linear pattern, k for a circular one. A
  checked instance is kept. Unchecking one skips it. A plain click on a previewed instance
  on the canvas skips it and previews again.
- **Edit Sketch Pattern.** The command is in the Sketch tab's pattern flyout and in Tools >
  Sketch Tools. It is enabled when one seed or instance of a stored pattern is selected. It
  opens the PropertyManager titled Edit Sketch Pattern, with the stored parameters (lengths
  in the document unit, angles in degrees) and skips filled in. The method and the seed
  rows are locked.
- **Keep constrained corners** is a Sketch Fillet check box.
- **Previews are protected.** While a sketch-edit preview is pending, a canvas click starts
  no drag and arms no relation pop-up.
- **Icons.** The eleven CM2 commands and Edit Sketch Pattern have their own glyphs in
  `CommandIcons.hpp`: blue sketch geometry, amber for what the tool adds and grey for what
  it removes.

The workspace toolbar is unchanged. The new command is in a flyout, so the
`module4.workspace` toolbar-fit constraint at 1280 × 800 is unaffected.

## Not done

- SOLIDWORKS skips a pattern instance by clicking its marker in the preview, and resumes it
  by clicking the marker again. Here a click on a previewed instance skips it, and a
  skipped instance is resumed from the list, because a skipped instance has no geometry on
  the canvas to click.
- Keep constrained corners with an arc operand.
- Offset on Surface (3D).
- Feature-pattern Instances to Skip (CM-265's T7 cases) belong to CM6.
- Course-corpus replay and per-variant acceptance of the CM2 rows (CM2-C).
- Windows, Linux, device and 8 GB resource runs.
