# CM5: drafted extrusions whose sections change shape

Status: production implementation, verified on the available Mac (CM5.e.1). Native
replay (CM5.e.2), Windows, Linux and the physical 8 GB baseline are not covered here.

## Problem

The exact engine drafted a straight extrusion with `BRepOffsetAPI_DraftAngle`. That
operator keeps the prism's topology: every side face is tilted, and no face may vanish
or meet a face it did not meet before.

The T5 Tutorial 1 feature drafts Direction 1 (10 mm) by 35 degrees. The course's
default taper is inward, and the tutorial does not choose Draft outward. Each side face
then moves 10 tan 35 = 7.0 mm at the top, which changes the section partway up:

| Event | Offset (mm) | Height (mm) |
| --- | --- | --- |
| Diameter 15 holes reach the R13 slot ends | 2.75 | 3.93 |
| Neck between the notch apex and each R5 bar fillet closes | 5.6126 | 8.0156 |
| Fork-arm tip faces vanish | 5.6140 | 8.0176 |
| Hub hole reaches the R19 boss | 6.25 | 8.93 |

Outward, the four R5 fillets between the bar and the slot collapse at 5 mm (7.14 mm high)
and the hub hole closes at 6.5 mm (9.28 mm high).

Figure 5-1 of the course shows that the feature builds. The engine refused it in both
directions: inward with "Exact draft construction failed", outward with "Kernel
produced an invalid shape".

## Behaviour

The section at height z is the mitred offset of the profile by z tan(angle):

- Every face moves along its own normal and keeps sharp edges with its neighbours.
- A face that vanishes is dropped, and its neighbours meet in a ridge.
- A hole that reaches the outer wall opens it, leaving a crater.
- Holes taper opposite to the outer wall, as before.
- If the whole profile closes before the requested depth, the feature is refused with
  `InvalidGeometry` ("Draft closes the profile before the requested depth"). The
  engine never builds a shorter body than the requested depth. Example: a 20×10
  rectangle drafted 35° inward over 10 mm closes at 7.14 mm.
- Where faces that were not neighbours pass each other, the offset folds over. The
  folded part is not material, so parts of the section can stand apart. In the course
  model the fork-arm tips separate from the body in the top 2 mm of Direction 1. The
  solid stays one body, because the arms join it lower down.

## Construction (`src/geometry/occt/DraftSweep.cpp`)

`extrude()` still tries `BRepOffsetAPI_DraftAngle` first. If that fails with
`InvalidGeometry` or an OCCT `Standard_Failure`, `sweptDraft()` builds the same solid
with one boolean. Inward it cuts the prism; outward it fuses onto the prism:

- **Wedges.** Each profile edge removes (inward) or adds (outward) the material between
  its straight wall and its drafted plane or cone. The wedge is limited to the strip
  perpendicular to the edge: a prism of a triangle for a line, a revolve for an arc.
- **Corner pieces.** At a corner that is reflex with respect to the changing side, the
  two strips leave a gap. The corner piece fills it: the fan between the two side
  normals, intersected with both edges' carrier strips.
- **Clearance.** Tool faces stand 1e-3 mm clear of the walls on the unchanged side, so
  no tool face coincides with a prism wall.
- **Clean-up.** `SimplifyResult()` merges result faces that lie on the same surface.

Blind, Midplane and ThroughAll (which becomes Blind) use this fallback. Results that
built before keep the old path and the old history, because the fallback only runs
after DraftAngle fails.

## Why it does not over-cut

- A mitred offset removes at least the disk erosion. So material within distance d of
  the boundary is always removed.
- A strip limited to its edge's perpendicular zone only reaches points whose distance
  to that edge equals their distance to its carrier.
- In the fan at a reflex corner, the removed set is {distance to carrier a < d} ∩
  {distance to carrier b < d}, which is the mitred offset's removal near that corner.
- At convex corners the strips overlap, and their union is correct.
- The result is the union of these local removals. Where the offset folds over, as at
  the closing neck, the union removes the folded part and keeps the parts that stand
  apart. That is the region with positive winding number of the mitred offset loop.

## Verification

`tests/core_modeling/course_t5.cpp` (`cm5.course_t5`) checks the engine against a
kernel-free oracle in `tests/core_modeling/CourseT5.hpp`:

- Volumes match to 1e-7 relative. The observed agreement is about 2e-10 inward and
  2e-11 outward.
- Cross-sections of the body at 2, 5, 8.5 and 9.5 mm inward, and at 5, 8 and 9.5 mm
  outward, match the oracle's section areas to 12 significant digits.
- Every drafted side face of the result is traced from the feature's history.

The oracle builds each section from the profile alone, with no kernel:

- it computes the mitred offset and drops vanished elements;
- it splits the loop at exact self-crossings and keeps the counter-clockwise loops;
- it subtracts the hole disks by exact clipping;
- it integrates the volume with adaptive Simpson.

The red check fails with "Exact draft construction failed" when the fallback is
removed. Evidence: [CM5.e course evidence](../testing/core-modeling-cm5-e-course.md).

## Limits

- Line and arc profile edges only. Other edges are refused with
  `UnsupportedOperation`.
- Blind, Midplane and ThroughAll only. Up-to modes still use DraftAngle alone and refuse
  sections that change shape.
- Each corner piece is built locally. The argument above covers the course profile,
  including the closing neck, and the test checks it. Other profiles where several
  corners' mitre regions overlap are not proven.
- Drafted-face history is matched geometrically: each wall maps to the result faces on
  its edge's drafted surface. Edge history is only what the boolean reports.
- Whether the solid matches SolidWorks geometry exactly has not been checked. The course
  shows only that the feature builds and how it looks.

## Not done

- Native replay of the course workflow (CM5.e.2) is still open.
- The remaining course fixtures are still open: the T5 thin Midplane, the open thin and
  revolve cases, T6 contours and open-cut sides, and T8 standalone draft.
- Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c and 7.4c
  remain Blocked.
