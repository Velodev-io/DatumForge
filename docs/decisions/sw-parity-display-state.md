# SP-N — Hide/Show kept between sessions

5 December 2026. Fourth item of stage 1 of the user's completion request ("close
everything … do everything one by one"). It closes the open item "persisting Hide/Show"
from SP-H and SP-K. Branch `review/sw-parity-n-20261205` is stacked on SP-M. Preserve
deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB baseline. Commit
and push the verified scope; no force-push.

## Problem

Hide/Show on sketches, datum planes and axes and the principal planes was kept only in
memory. After a project was closed and reopened, or the application restarted, every
sketch and datum returned to its default state. SolidWorks keeps these choices with the
part.

## Behaviour

- Hide and Show on a sketch, sketch plane, datum or principal plane is kept. This
  applies to the FeatureManager menu, the Datums browser check boxes and the graphics
  area's Hide. The choice is still there after saving, closing and reopening the
  project, and after restarting the application.
- A choice applies to the sketch's current state, as in SP-H: a feature absorbing a
  shown sketch hides it again.
- Hide/Show still changes nothing in the model. The revision, undo history and the
  saved file are the same as before the toggle.

## Storage

- The choices are stored in the user's settings (`QSettings`, the same store as window
  layout and shortcuts). They are not stored in the project file.
- The key is `display/<document id>`. The value is compact JSON, `{"sketches": {...},
  "datums": {...}}`. It holds only the choices that differ from the default:
  - sketches are shown unless a feature absorbed them;
  - datum outputs are shown, while principal and sketch planes are hidden.
- When every choice is back at its default, the key is removed.
- The choices are loaded once per document, when the document is first shown. Opening a
  different project clears what was loaded and reads the new project's documents.

## Why not in the project file

The CM4 decision ([core-modeling-cm4-native.md](core-modeling-cm4-native.md)) says
display toggles are per document and do not change definitions, revisions, history,
saved state or geometry. `cm4.datum_contracts` checks that the revision and records stay
the same after datum toggles. Writing Hide/Show into the file would need a new
undoable, revisioned record and a new reader rank. Keeping it in the user's settings
gives SolidWorks' behaviour on this computer without that change.

## Difference from SolidWorks

- The choices stay on the computer that made them. They do not travel with the file to
  another computer or user.
- A copy of a project (Save As, or a copied file) keeps its document ids, so the copy and
  the original share the same choices.
- The settings entries are not cleaned up when a project file is deleted.
