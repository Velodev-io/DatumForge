# CM1 — Relation rows CM-258 to CM-263: lines, relation management, the pop-up toolbar and Perimeter Circle

11 December 2026. Branch `review/cm1-c-relation-rows-20261211`, from `main` at `28f2c77`
(after pull request #16 merged). Preserve the deferred gates 6.1b/6.4c/7.4c, worker
ownership of exact geometry and the physical 8 GB baseline.

The rows were added to the register on 11 December 2026, from the CM0.a proposals. The
course pages behind each decision are cited. Where the course is silent, the decision says
so and names the SOLIDWORKS behaviour it follows.

## Problem

- **CM-258, Horizontal and Vertical on lines (T4 p13).** The course says the relation
  "forces one or more lines or centerlines" horizontal. It also says an external entity
  "such as an edge, plane, axis, or sketch curve on an external sketch" can act as the line.
  - The relation list refused Horizontal or Vertical for exactly two selected lines. Only
    three or more entities went through the per-member batch.
  - Convert Entities could not take a datum plane or a datum axis as a source.
- **CM-259 and CM-260, Parallel, Perpendicular and Equal (T4 p14, p17).** The solver had
  them. No native command test used them, with centerlines or with projected edges.
- **CM-261, relation management (T4 p13, p18, p36).** The sketch panel listed every
  constraint and deleted one at a time. There was no list of the selection's relations, no
  Delete All, and no Display/Delete Relations command.
- **CM-262, pop-up relation toolbar (T4 p18, p31–32).** Not implemented.
- **CM-263, Perimeter Circle (T3 p6).** Not implemented. The sketch had a centre-radius
  circle and a 3 Point Arc.

## Decision

**1. One validation for the list and the toolbar.** `SketchPanel::relationReason(kind, ids)`
says why a relation cannot be made for a selection, or returns nothing when it can. The
PropertyManager relation list enables its rows with it, and the pop-up toolbar offers
only the kinds it accepts. `SketchPanel::applyRelation(kind, ids)` checks it again and
makes the relation through the existing draft, undo and Finish path.

**2. A relation needs geometry that can move.** This is the SOLIDWORKS rule. Converted
members are read-only, whether projected edges, vertices, plane traces, axis traces or
lines of another sketch. A selection made only of them is refused: "Converted members
cannot move; select drawn geometry too". In a selection that also has drawn geometry, a
converted member acts as the line of Parallel, Perpendicular, Collinear and Equal. For
Horizontal and Vertical, the course lets an external entity act as the line. A converted
line cannot turn, so it is accepted only when it already lies that way: "A converted line
that is not horizontal cannot move". The relation is then stored on both lines. The
converted line's own relation is already true, and the solve reports it Satisfied, not
conflicting, with the Fixed ends that hold that line. `cm1.relation_rows_native` checks
this.

**3. "One or more lines" includes two.** Horizontal or Vertical on two or more lines, and
Fixed on two or more entities, apply member by member (`batchSelection`). Two points keep
the point-pair Horizontal and Vertical of CM-017 and CM-018.

**4. Datum planes and axes act as lines: conversion version 5.** In SOLIDWORKS a plane or
an axis seen edge-on in the sketch behaves as a line. Here, Convert Entities accepts a
`Plane` or `Axis` source (a datum or a sketch plane) and writes a read-only Line. This
follows the earlier conversion versions:
- `model::Conversion::datumLines` makes a conversion version 5, with `curves` "Conic".
  Version 5 requires the version 4 flags, and only version 5 accepts plane and axis
  sources.
- The Support editor sets it only when a plane or axis source is present. Other
  conversions stay at version 4.
- `ProjectStore` writes the manifest suffix `;conversion-v5=1` (reader rank 23) when a
  version 5 conversion exists. A project whose manifest lacks it is refused with
  `IncompatibleSchema` ("Version 5 conversion reader manifest required"), as for
  versions 2 to 4.
- The worker (`geometry::convert`) projects:
  - **a plane** only when it is edge-on (normal within 1e-9 of the sketch plane). Its
    trace is the line along `sketch normal × plane normal`;
  - **an axis** only when it is not normal to the sketch. Its trace is its projection.

  Each trace is a 100 mm segment centred on the trace point nearest the sketch origin,
  with Fixed ends named by the source slot. A plane at an angle, or an axis normal to
  the sketch, is refused with `InvalidGeometry`.

The 100 mm length is a display choice. A SOLIDWORKS plane or axis has no ends, so the
segment's ends are not course geometry. Relations use the trace's direction and position,
and Equal to a trace uses the 100 mm length.

**5. Existing Relations (T4 p13, p18).** Under the constraint list:
- an **Existing relations of the selection** list (`sketchExistingRelations`) shows each
  non-dimensional relation that touches a selected entity. Each row shows the kind, the
  entities named as in the entity list ("Line 3") and a status: Satisfied, Redundant or
  Conflicting, from the worker's last solve diagnostics;
- **Delete** removes the rows chosen;
- **Delete All** removes every listed relation.

Each deletion is one draft edit, so Undo restores it, and it is accepted only at Finish
Sketch. Relations generated by Convert Entities, and relations that keep a rectangle
construction, are refused with their existing messages, and then nothing is deleted.

**6. Display/Delete Relations (T4 p36).** The CommandManager Sketch tab and Tools >
Sketch Tools have a **Display/Delete Relations** command (`sketch.displayRelations`),
available while a sketch is being edited. Its dialog:
- lists every relation of the sketch, or only those of the selection, which is the
  default when something is selected;
- has three columns: Relation, Entities and Status;
- marks the chosen rows (Delete) or all listed rows (Delete All) for deletion.

OK applies the deletions as one draft edit. Cancel changes nothing.

**7. The pop-up relation toolbar (T4 p18, p31–32).** A canvas selection arms the toolbar:
a plain click or Ctrl/Cmd/Shift-click on an entity, in Select / drag, while editing a 2D
sketch.
- **Showing.** It appears 400 ms after the pointer rests. Each pointer move restarts
  the wait, so it appears "when the mouse is still". It is a frame inside the canvas,
  just below and right of the pointer, kept inside the canvas.
- **Buttons.** One per relation that needs no value and passes `relationReason`, in the
  relation list's order: Make Horizontal, Make Vertical, Make Collinear, Make Parallel,
  Make Perpendicular, Make Tangent, Make Equal, Make Coincident, Make Midpoint, Make
  Concentric, Make Coradial, Make Symmetric, Make Intersection, Merge Points and Fix.
  Relations that need a value or other input (Length, Distance, Angle, Radius, Curve
  tangent, Pierce) stay in the PropertyManager.
- **Applying.** A button applies its relation to the selection, through
  `applyRelation`.
- **Hiding.** The toolbar hides when the pointer moves more than 96 logical pixels
  (Manhattan distance) from where it appeared: T4 p32, "the toolbar disappears if the
  cursor moves away". It also hides on a press, a drag, Esc, a tool change and the end
  of the edit. After moving away, it stays hidden until the next pick.

The SOLIDWORKS toolbar shows icons. This one shows text labels, because the application
has no relation icon set. The course's examples are Make Horizontal for two points and
Make Collinear for lines.

**8. Perimeter Circle (T3 p6).** "Perimeter Circle" is a sketch tool. It shares the
Circle button's flyout in the CommandManager Sketch tab (`sketchCircleFlyout`), as in
SOLIDWORKS, and it is beside Circle in the tool list and in Tools > Sketch Entities. A
separate button had widened the Sketch tab until Smart Dimension no longer fitted at
1280 × 800 in the Linux CI run. It takes three clicks on
the circle's periphery (typed coordinates work too). The result is the existing `Circle`
entity plus relations, so it needs no new entity type and no schema change:
- **Free clicks.** The circle passes through the three clicks. Clicks that are repeated
  or in a line are refused ("Perimeter points must be distinct and not collinear").
- **A click on a point.** The point is put on the circle (Coincident).
- **A click on a line, circle or arc.** The circle is made tangent to it (Tangent).
- **Three clicks on three lines.** The circle is the one tangent to all three lines,
  inscribed or escribed, whose contact points are nearest the clicks. Three parallel
  lines are refused.
- **Mixed picks.** The circle starts through the clicks, and the solve applies the
  relations.

The course page describes only the three points on the periphery. Tangency to clicked
lines is SOLIDWORKS inference behaviour, not course text. The geometry is
`sketch::createPerimeterCircle`, which is pure sketch-model code and unit tested. While
the tool waits, the canvas shows the clicks so far and a preview circle through the
pointer, with a prompt ("click point 2 of 3 …").

## Not done (recorded open)

- **Course-figure fidelity.** The toolbar uses text, not the SOLIDWORKS icons.
- **Infinite traces.** Plane and axis traces are 100 mm segments, not infinite lines.
- **Datum sources with other roles.** A face or edge used as a plane or axis source is
  not converted as a trace: Convert Entities treats a face or an edge as its own
  geometry.
- **Line of another sketch, unconverted.** A line of another sketch acts as a line only
  after Convert Entities. It cannot be picked directly from that sketch, as with the
  earlier rows.
- **Per-variant acceptance.** It is not claimed, and the platform, device and resource
  gates stay Blocked.
