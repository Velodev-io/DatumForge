# CM2 — T3 course corpus and per-variant acceptance

12 December 2026. Branch `review/cm2-c-course-acceptance-20261212`, from `main` at
`dc571d9` (after pull request #20 merged). Preserve the deferred gates 6.1b/6.4c/7.4c,
worker ownership of exact geometry and the physical 8 GB baseline.

## Problem

The CM2 register rows cite the T3 "Editing Part" pages, but no T3 example had been built.
The rows had no per-variant outcome of the kind CM1-D gave the CM1 rows, and the checker
did not enforce one for CM2. Two native gaps from CM2-B remained: spline/spline and
spline/arc fillets (CM-053), and the trim methods Trim away inside/outside, Trim to closest,
Dynamic extend and Extend to apparent intersection (CM-043 to CM-047) had no native case.

Rebuilding the tutorials found four things the app could not do as the course does:

- **Trim to closest on curves.** T3 Tutorial 1 steps 21 and 27 use Trim to closest on
  circles and arcs. The app offered it for lines only.
- **Trimming one of several cuts.** Power trim on a circle or arc split the rest at every
  intersection. After the first lobe of Tutorial 1, the radius 40 arc was in ten pieces, and
  the next lobe's neck was a separate arc, so the course's next click trimmed the wrong
  piece.
- **Select chain.** T3 p. 33: Offset Entities selects the whole chain from one entity, and
  Select chain is on by default. The engine could do this, but the desktop had no option for
  it.
- **Mirroring onto the mirror line.** Tutorial 2 draws a section whose lines start and end
  on the centerline. Dynamic Mirror copied those end points to coincident points, gave each
  pair a Symmetric relation, and gave a corner shared by two lines two identical Symmetric
  relations. The solver refused the result as conflicting. It also mirrored the centerline
  when it was selected with the entities.

## Decision

**1. Trim to closest takes a circle or an arc.** It removes the picked part between its
closest intersections. This is the same removal Power trim makes, and the edit record keeps
the method the user chose. The other straight-line methods stay line-only.

**2. A trimmed circle or arc loses only the picked part.** The rest of a circle stays one
arc, from the end of the removed part round to its start. An arc keeps the parts on either
side, at most two. Lines already worked this way. Arcs of the same circle that only meet at
their ends cut nothing. A first version also skipped every boundary on the same circle, but
falsification showed no course case needs it, so it was removed: an arc that overlaps the
trimmed curve is still refused as overlapping and needs explicit repair.

**3. Offset Entities has Select chain**, selected by default as in SOLIDWORKS. With one
entity picked, it offsets the chain joined to it end to end. Entities picked one by one
still form an explicit chain. Clearing the option offsets the picked entity alone.

**4. Mirror and Dynamic Mirror treat the mirror line exactly.**

- The mirror line is not copied when it is selected with the entities.
- An end that lies on the mirror line is shared by the copy.
- Each mirrored point gets one Symmetric relation, also where two lines share it.
- A line that lies along the mirror line is skipped.

**5. The T3 tutorials are the CM2 course corpus.** `cm2.course_t3_native` builds T3
Tutorials 1–3 natively with nothing seeded. `tests/core_modeling/CourseT3.hpp` gives each
tutorial's exact curves and area from the course values, without the kernel. Each sketch is
also extruded 10 mm, and the measured volume is checked against the oracle's area. The
course does not make that check; the extrusion is undone afterwards.

**6. Every CM2 row records per-variant acceptance in the CM1-D scheme.** Each row names the
course cases it requires (`required_option_cases`, or the existing
`required_operand_cases`). Each case records its outcome, its store and native evidence, and
its scales. The row also records the layer fields: contract, implementation, engine,
storage, native and full acceptance. `tools/check_core_modeling.py` now enforces these for
CM2 as it does for CM1. Full acceptance starts with `Blocked:` on every row.

**7. CM2.a and CM2.c pass on the available Mac. CM2.b, CM2.d and CM2.e stay In progress.**

| Task | Status | Basis |
| --- | --- | --- |
| CM2.a | Pass | Split and descendant identities and affected-constraint disclosure are defined for every operation and verified, natively too |
| CM2.b | In progress | Implementation gaps against the course remain: the Power trim drag trace, the Dynamic extend fallback to the apparent intersection, mirror while drawing, merging a line with its mirror, Display instance count, a model face picked in Offset Entities, and a chamfer of lines that do not intersect |
| CM2.c | Pass | Edit records, pattern definitions and undo persist with compatibility checks; disclosure prevents silent loss of a controlling dimension; ambiguous references are refused until repaired |
| CM2.d | In progress | Native controls exist for every operation, but the drag-trace and draw-time mirror interactions are missing |
| CM2.e | In progress | 11 of the 59 required cases are partial (2), store only (1) or not covered (8) |

Windows, Linux, devices, the physical 8 GB baseline and installed builds stay Blocked for
every task.

## Deviations from the course

These are recorded in the verification record and in the test's comments.

**Tutorial 1**

- Grid snap is 1 mm here, against the course's 10 mm grid. Every drawn point is the course's
  point.
- The course's lines end on the radius 40 circle at x = √1500, which is off the grid. The
  lines are drawn to (30, ±10) instead, and Trim to closest removes the part inside the
  circle. The course does not need this step.
- Trim to closest needs the curve chosen first, with a Ctrl/Cmd-click, then a click on the
  part to remove. The course removes the part under the cursor in one click.
- The radius 5 and radius 25 circles are snapped at their course radius. The radius is then
  set with a Radius relation, which stands for the Circle PropertyManager's Radius spinner.
- Circular Sketch Pattern does not offer Dimension radius or Dimension angular spacing. The
  course clears both, so the result is the same. It does not offer Display instance count
  either, which the course selects.

**Tutorial 2**

- The course turns Dynamic Mirror on before drawing. Here it runs once, after the left half
  of the section and its circle are drawn.
- The course merges the bottom line and the top line each with its mirror into one entity.
  Here each is two lines that share the point on the centerline. The region, the extruded
  volume and every other curve are the same.
- There is no Dimension each fillet check box. Several corners filleted with one radius get
  Equal relations, as the course's cleared box does. No radius dimension is added.
- Keep constrained corners is off by default, and the course does not mention it. So the
  fillets list the Symmetric relations of their corners for confirmation. SOLIDWORKS keeps
  constrained corners by default.
- The course's "Distance-distance, Equal distance" chamfer is the Equal distance method
  here. The course's message box is a list of the relations to be lost, with a consent check
  box. As in the course, the first chamfer asks and the second does not.

**Tutorial 3**

- No deviation in the editing steps. The Arcs/Lines radio buttons are the Cap ends list
  here.

**Exercises 1–4 (pp. 37–40)**

- Not built. They have no steps, only figures with reference dimensions.

## Consequences

- `cm2.course_t3_native` is a new native test, run at five Cocoa scales.
- The change to the circle and arc trim changes one engine expectation. A circle cut by two
  crossing lines, trimmed in one quadrant, now keeps one arc of 270°, not three.
- The Offset Entities PropertyManager has one more check box. A native test that offsets one
  converted edge on its own now clears Select chain.
- There are no worker, wire or store format changes. The UI holds no exact geometry.
