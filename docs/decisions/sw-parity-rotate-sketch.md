# SP-S — Rotating the view while sketching

5 December 2026. Ninth item of stage 1 of the user's completion request ("close
everything … do everything one by one"). It closes the open item "rotating while
sketching" from SP-B, SP-H and SP-K. Branch `review/sw-parity-s-20261205` is stacked on
SP-R. Preserve deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB
baseline. Commit and push the verified scope; no force-push.

## Problem

Since SP-B a sketch is edited on a transparent canvas over the 3D view, with the 3D
camera locked Normal To the sketch plane. The canvas receives the mouse, so the view
could only pan and zoom while sketching. In SolidWorks the view can be rotated in an
active sketch, geometry can still be drawn on the sketch plane, and Normal To brings
the view back.

## Behaviour

While a sketch is being edited:

- The SolidWorks mouse of the 3D view applies (SP-E):
  - middle drag rotates;
  - Ctrl+middle drag pans;
  - Shift+middle drag zooms;
  - Alt+left drag rotates and Alt+Shift+left drag pans, for trackpads.
  Space+left drag and two-finger scroll still pan, and the wheel and pinch still zoom.
- Arrow keys rotate by 15 degrees, Shift+arrow keys by 90 degrees, and Alt+Left/Right
  turn the view about the view direction.
- The standard views (Front, Top, Right, Isometric) orient the view and are available
  while sketching, also in a part with no solid yet. Front on a sketch on Front Plane is
  exactly Normal To.
- **Normal To** (Ctrl+8, View menu, or the canvas right-click menu when rotated) returns
  the view to the sketch plane.
- In a rotated view the sketch is drawn in place on its plane: circles and arcs appear
  as ellipses. Clicks, drags, picking and dimensions work on the plane point under the
  cursor, so geometry can be drawn in any view that is not edge-on.
- Editing a sketch starts Normal To its plane, as since SP-B. Finishing keeps the view.
- In a 3D sketch the entities are drawn at their true depth, and the triad shows the
  world axes as the camera sees them. Tab keeps a rotated view and changes only the
  plane new points go on.

Outside a sketch nothing changes. The flat canvas used without a 3D view keeps its
middle-button pan.

## How it works

The canvas keeps a camera rotation relative to the sketch plane: three rows giving the
screen right, screen up and toward-viewer axes in plane coordinates. Identity rows are
Normal To.

- The view is orthographic, so plane and screen are related by an affine map.
  `SketchView::screen` applies the rows; `SketchView::local` intersects the view ray
  through a pixel with the plane. With identity rows both reduce exactly, bit for bit,
  to the earlier Normal To mapping, so existing sketch behaviour is unchanged.
- Panning moves the view centre along the plane by the plane offset under the pointer
  movement. Zoom to Fit frames the sketch on the screen axes.
- The canvas reports its camera frame (`SketchView::cameraFrame`: plane origin, screen
  right and screen up in world space). `MainWindow::syncSketchCamera` locks the 3D view
  to that frame, centre and zoom, so the model stays registered under the sketch.
- Rotations are composed in double precision and kept orthonormal. A view that comes
  back within 1e-9 of Normal To snaps to exactly Normal To.
- The UI still owns the display only. No model, command or file format changes.

## Fix found while verifying: Edit Sketch no longer dropped

Opening a FeatureManager row's menu selects the row, and selecting it can start worker
work. Edit Sketch and Edit Feature returned without doing anything while that work
was running. The new native case hit this every time in the offscreen CTest run. A
user could hit it as well: the command just did nothing.

Edit Sketch, Edit Feature and double-click edits now wait for the worker to settle and
then open the editor. This is the same pattern as Suppress/Delete (`deferredIntentChange`)
and Rename (`deferredRename`). The row is found again by its key, because the tree may
be rebuilt in between.

## Not done

- The active sketch is drawn over the model even where the part hides it. Accepted
  sketches outside editing are still hidden behind the part (SP-O).
- Seen almost edge-on (within about 1 degree), the view ray is nearly parallel to the
  plane. Clicks are then projected onto the plane rather than intersected with it.
- SolidWorks flips the view to the back of the plane when Normal To is pressed a second
  time. Here a second Normal To does nothing.
- There is no option to keep the current view when a sketch is opened (SolidWorks'
  "Auto-rotate view normal to sketch plane"); editing always starts Normal To.
