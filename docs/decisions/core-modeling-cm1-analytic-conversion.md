# CM1 — Converted circles and arcs stay circular

10 December 2026. Branch `review/cm1-analytic-conversion-20261210`, from `main` at
`73487c2` (pull request #9 merged). It is the next CM1 item on the open-work list: a
projected circular edge had no centre, so Concentric and Coradial could not use it.
Preserve deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB
baseline.

## Problem

Convert Entities turned every curve that is not a straight line into an exact rational
B-spline (`geometry/occt/Convert.cpp`). A projected circle was therefore a Spline in the
sketch. Concentric, Coradial, Equal and Radius need a Circle or Arc operand, so none of
them could use a projected circular edge. Register rows CM-022 (Concentric) and CM-023
(Coradial) recorded those operand cases as not covered.

## Decision

The user decided on 10 December 2026 that a converted circle or arc may show its size
and angles as dimensions. SOLIDWORKS shows no dimensions on converted entities; this
differs from it.

- A circular source whose axis is parallel to the target sketch's normal converts to a
  **Circle** (a full circle) or an **Arc**. Its projection is a circle of the same radius
  times the conversion scale. The conversion's rotation and translation move it.
- Its centre is a generated point, held by a Fixed relation, like every other converted
  point.
- A Circle gets a generated **Diameter** dimension. An Arc gets generated **Radius**,
  **StartAngle** and **Sweep** dimensions. Together they fix the curve, so a converted
  circle or arc is fully defined, as before.
- The generated dimensions are driving and are drawn on the canvas. They are read-only:
  changing, removing or making one driven is refused with `UnsupportedOperation`, like
  the Fixed relations. A double-click on one in the desktop shows the read-only message
  and opens no Modify dialog.
- A circle in a tilted plane projects to an ellipse and still converts to a spline. An
  ellipse, a spline and any other curve also still convert to splines.

An arc runs counter-clockwise about the sketch normal. A source arc whose axis points
away from the target normal runs the other way in the sketch, so its start angle is
taken at the source's last end point; the sketch arc has the same two end points.

## Identities

- The curve keeps the identity a spline had: `curve/<key>`, derived from the conversion
  id (`slot/<n>` for slot identity).
- The centre is `<key>/center`.
- Each generated dimension's id is a UUIDv5 of the curve's id with the lower-case kind
  (`diameter`, `radius`, `startangle`, `sweep`), as each Fixed relation's id is a UUIDv5
  of its point's id with `fixed`. `model::generatedConstraint` recognises both, and the
  editing rule and the desktop use it.

## Storage

A conversion with `curves: "Analytic"` is version 3. Version 3 also carries the
version 2 fields `identity` and `copies` when they are set. A version 3 map without
`curves`, or with another value, is refused; a version 1 or 2 map with `curves` is
refused.

The project reader requirement is rank 21, `;conversion-v3=1`. A file that holds a
version 3 conversion with an older manifest is refused with `IncompatibleSchema`, so an
older reader cannot open it and misread the circles.

Only new conversions made in the Support editor are version 3. An existing conversion
keeps its version and its spline members: turning an existing spline member into a
circle would change the member's kind under relations that already use it.

## Not done

- Ellipses and splines in parallel planes still convert to splines, so an ellipse or
  spline operand of a projected edge (CM-033, CM-034) still has no case.
- A projected circle is picked from the PropertyManager's entity list in the native
  test, not on the canvas or in the viewport.
- The desktop's read-only message is replaced by the sketch status when the worker next
  reports. The same happens for the existing converted-member delete refusal.
- There is no way to convert an existing version 1 or 2 conversion to version 3 other
  than removing it and converting again.

Superseded in part later on 10 December 2026: a version 4 conversion also keeps a circle
in any other plane, and an ellipse, elliptical. See
[core-modeling-cm1-conic-conversion.md](core-modeling-cm1-conic-conversion.md).
