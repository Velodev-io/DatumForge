# SP-O — Sketch picking respects the part

5 December 2026. Fifth item of stage 1 of the user's completion request ("close
everything … do everything one by one"). It closes SP-H's open item "occlusion test for
sketch picking". Branch `review/sw-parity-o-20261205` is stacked on SP-N. Preserve
deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB baseline.
Commit and push the verified scope; no force-push.

## Problem

Sketch curves in the graphics area are drawn with the depth test, so the part hides the
parts of a sketch that lie behind it. Picking ignored this. A click on a face could
select a sketch drawn behind it, which SolidWorks never does.

## Behaviour

- A click selects a sketch only where its curves are visible.
- Where a curve is hidden behind the part, the click goes to the face in front of it.
- Curves lying on a visible face are picked, as before. This covers a sketch on a face
  or on a plane coplanar with one.

## How

`Viewport::pickSketch` still looks for the nearest curve within 6 pixels. For a
candidate point on a curve, it casts the view ray through that point and finds the
nearest displayed mesh triangle on it. The point is hidden when the triangle is closer
by more than max(0.01 mm, 0.1 % of the view span). The ray goes through the curve point,
not the cursor, so a curve on a tilted face is not compared with a different spot of
that face. Section views are honoured, as in face picking.

The ray and triangle search used by face picking (`Viewport::pick`) moved into two
shared helpers, `viewRay` and `nearestTriangle`. Face picking is unchanged.

## Not done

- Sketch picking does not consider other sketches or datum planes as occluders. In
  SolidWorks, too, sketches and planes do not hide each other.
- Tessellation: on a concave curved face the display mesh can lie up to the
  tessellation tolerance in front of the true surface. A sketch drawn exactly on such a
  face could then be treated as hidden. Sketches are planar, so this only arises for
  curves along a curved face's boundary.
