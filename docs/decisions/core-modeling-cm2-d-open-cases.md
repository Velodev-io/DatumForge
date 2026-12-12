# CM2-D — the two CM2-C app bugs and the open CM2 course cases

12 December 2026. Branch `review/cm2-d-fixes-open-cases-20261212`, from `main` at `394e6b2`
(after pull request #21 merged). Preserve the deferred gates 6.1b/6.4c/7.4c, worker
ownership of exact geometry and the physical 8 GB baseline.

## Problem

CM2-C recorded two app bugs and left 11 CM2 acceptance cases open: 2 partial, 1 store only
and 8 not covered.

The two bugs:

- **Finish after a refused extend.** With the Trim tool still active after the worker
  refused a Dynamic extend preview, Finish Sketch kept answering "Apply or cancel the line
  edit preview before finishing". No preview existed. The request's before-state was never
  cleared when the worker refused it.
- **Label "Radius 0 mm".** A Length, Distance, Angle or Radius relation added in the
  PropertyManager carried only its expression. Its value stayed 0 until the worker solved
  the draft, so the label read 0 in the meantime.

The open cases, from T3 "Editing Part" and T5 pp. 6–7:

| Row | Case |
| --- | --- |
| CM-041 Power trim | Circle or arc part (partial); drag a trace across entities; extend or shorten by click and move (T3 p. 11) |
| CM-042 Corner | Line and arc, or two arcs (store only) |
| CM-045 Trim to closest | Extend by dragging to an entity (T3 pp. 12–13) |
| CM-046 Dynamic extend | Boundary out of reach: message or apparent intersection (partial; T3 pp. 11–12) |
| CM-054 Chamfer | Two lines that do not intersect (T3 p. 26) |
| CM-065 Offset Entities | A face or edge picked in Offset Entities (T3 p. 32) |
| CM-067 Circular sketch pattern | Display instance count (T3 p. 15, step 26) |
| CM-075 Dynamic mirror | Mirror while drawing; a line ending on the mirror line merges with its mirror (T3 p. 21, T5 p. 7) |

## Decision

**1. A refused line edit preview holds nothing back.** When the worker refuses a line edit
preview and no candidate arrived, the panel clears the request. Finish Sketch then
finishes, and the refusal message stays shown.

**2. A dimension relation shows its value when it is added.** `addRelation` evaluates the
expression with the draft's names. When the evaluated quantity has the right kind (length,
or angle), it becomes the relation's value. An expression that does not evaluate is left for
the worker to refuse, with its reason, as before. The worker's solve still sets the value it
solves to.

**3. Power trim drag trace.** In Power trim, a press and drag on the canvas draws a gray
trace. On release, the trace goes to the worker as a polyline of at most 512 points. The
worker walks it. Each curve it crosses is trimmed at the crossing, in the order the trace
meets the curves, as a click there would trim it. Each trim is one Power trim edit record.
A trace that crosses no curve is refused.

**4. Power trim click and move.** A click on a line's end picks the end up. The canvas
shows a rubber line from it. The next click sets where the end goes: the pointer projected
onto the line. The line keeps its identity and its Horizontal or Vertical relation. The
constraints on the moved end are disclosed for a decision. If the end is shared with another
curve, that curve stays and the line gets its own end. An end that would reach or pass the
other end is refused. Only lines are moved this way. An arc end clicked in Power trim is
trimmed as before.

**5. Trim to closest, drag to extend.** In Trim to closest, a line pressed and dragged to
another curve extends towards the release point, up to that curve. This uses Dynamic extend
with that curve as the boundary, and so falls back to the apparent intersection (decision 6).
The edit record keeps Trim to closest.

**6. Dynamic extend to the apparent intersection.** When boundaries are chosen and the line
cannot reach any of them, Dynamic extend extends it to the nearest apparent intersection
beyond the picked end. That is the intersection with a boundary line's own line, or with an
arc's whole circle. If there is none, the preview is refused: "The line cannot be extended
to intersect the selected boundary". With no boundaries chosen, nothing changes: every curve
bounds, and an extension with nothing beyond the end is refused as before.

**7. A chamfer of lines that do not meet.** The engine already measured the chamfer from the
two lines' apparent corner. It now has store and native cases. A distance shorter than the
gap extends the lines to the chamfer. A distance that consumes a line, or parallel lines,
are refused.

**8. Corner on a line and an arc, and on two arcs,** has a native case. The engine is
unchanged.

**9. Display instance count.** Circular and Linear Sketch Pattern have a Display instance
count check box, selected by default as in SOLIDWORKS. The pattern definition stores it as
the optional boolean parameter `display_count`, and Edit Sketch Pattern keeps or changes
it. While it is set, the canvas labels the pattern with its number of instances: a circular
pattern at its centre, a linear one at its first seed. A definition without the parameter
shows no count. Older files read unchanged. The store schema version is not raised, because
the parameter is optional and no older reader rejects it: `validatePatternDefinition`
accepts it, and nothing else reads it.

**10. A line ending square on the mirror line merges with its mirror.** Mirror and Dynamic
Mirror merge a line with one end on the mirror line and square to it with its own mirror.
The result is one line from the end to its mirror image, with the source line's identity.
The end on the mirror line stays as the line's midpoint, with a Midpoint relation. Dynamic
Mirror also adds a Perpendicular relation to the mirror line, unless the line's own
Horizontal or Vertical relation already fixes its direction. That way the sketch is not
redundant. The merged line's own dimensions, and Midpoint relations placed on it, no longer
hold and are disclosed. A slanted line, or one with neither end on the mirror line, is
mirrored as before. In T3 Tutorial 2, the bottom and top lines are now one line each, as in
the course.

**11. Dynamic Mirror while drawing.** Dynamic Mirror with one line selected and nothing else
turns mirroring on about that line, without opening the PropertyManager. Both ends of the
line show the symmetry mark. Each line, circle or arc a drawing tool then makes is mirrored
when the worker is idle, after any automatic relations. The worker computes the mirror as a
Dynamic mirror preview, and the panel applies it at once. If the mirror would remove a
constraint, it is shown for a decision instead. Dynamic Mirror again turns mirroring off.
So does the end of the edit, or deleting the mirror line. With other entities selected,
Dynamic Mirror opens the Mirror PropertyManager as before.

**12. The Trim / extend method list is refreshed when the method changes.** The source list
was filled for the method shown when the tool started. After a line-only method, Power trim
did not offer circles and arcs.

**13. A face picked directly in Offset Entities is not built.** Offset Entities takes sketch
curves. A model face or edge is converted into the sketch first (Convert Entities), then
offset, and that path passes natively (`EngineGapsNative::offsetConverted`). An offset
picked from a face would have to stay associated with the face's edges when the model
changes. That needs an Offset support kind in the support model, which does not exist. The
case stays Not covered, with this reason in the register (T3 p. 32).

## Consequences

- No wire command, worker command or store schema version changed. The edit request takes new
  optional keys: `trace`; `end`, `to_x` and `to_y` for Power trim; `to_x` and `to_y` for
  Trim to closest; and `display_count` for patterns. The worker validates each one.
- Every candidate is still computed by the worker. The desktop sends picks, traces and
  options, and shows what comes back. The trace and the rubber line are display only.
- Feature-pattern Instances to Skip belongs to CM6 and is not touched.
- CM2.b and CM2.d stay In progress for the face picked in Offset Entities. CM2.e passes on the
  available Mac: every case that exists is verified in store and native tests, and the
  unsupported offset cases are documented.
- Full acceptance stays Blocked on every row: Windows, Linux, devices, assistive technology,
  the physical 8 GB baseline, installed builds and deferred 6.1b/6.4c/7.4c.
