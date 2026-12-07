# SP-R — Rolling back sketches, curves and datums

5 December 2026. Eighth item of stage 1 of the user's completion request ("close
everything … do everything one by one"). It closes SP-K's open item "rolling back
sketches, datums and curves". Branch `review/sw-parity-r-20261205` is stacked on SP-Q.
Preserve deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB
baseline. Commit and push the verified scope; no force-push.

## Problem

The rollback bar (SP-K) rolled back modeling features only. Sketches, 3D sketches,
curves and reference planes and axes below the bar stayed active and were still drawn.
The bar could not be placed above them. In SolidWorks every row below the bar is rolled
back.

## Behaviour

- The bar goes above any top-level row of the history: a feature, sketch, 3D sketch,
  curve, plane or axis.
  - **Rollback** is on the menu of each of those rows.
  - Dragging the bar, Roll Forward, Roll to Previous and Roll to End move it between
    any rows.
- Everything below the bar is rolled back, including the profile sketches nested under
  a rolled-back feature. Rolled-back rows:
  - are grey, with "(rolled back)" in the tooltip;
  - are not rebuilt or drawn;
  - have Edit Sketch and Edit Feature disabled;
  - ask to roll forward first when double-clicked.
- Rows above the bar come first in the tree. A sketch made while the bar is up is shown
  above it, as in SolidWorks.
- Parts with modeling features, model supports, or only sketches show the bar. A part
  kept as a legacy history (history features and no model supports) has none, as before.

Each move is one `SetModelSupports` command, so Undo and Redo restore it.

## Storage

- The support model may carry `rolled_back`: ids of sketches, 3D sketches, derived
  curves and datum definitions. It has the same rules as SP-Q's `suppressed` list.
  - It is written only when not empty.
  - A datum output stands for its datum, so all outputs of one datum roll back together.
  - Unknown or repeated ids are refused.
  - Removing a support removes it from the list.
- Modeling features keep SP-K's `rolled_back: true` intent flag.
- Files that use the list need reader rank 19 (`;support-rollback=1`). An older manifest
  is refused on open.
- The worker skips rolled-back supports as it skips suppressed ones. A model where an
  active row uses a rolled-back one fails to resolve and is refused.

## Where the bar can go

`model::rollPart` rolls back a top-level row and every row after it, in the order
`model::partHistory` shows with nothing rolled back. That order is a rebuild order, so
no row above the bar uses a row below it.

- A nested profile sketch stands for the feature it is under.
- If a datum's outputs are on both sides of the chosen row, the bar moves up to its first
  output.

`model::partHistory` lists the rows above the bar first, then the rolled-back rows. That
keeps the rebuild order and leaves one contiguous tail below the bar.

## Not done

- History (Module 5) features cannot be rolled back. Placing the bar above one is refused
  with a message; their rows come before the modeling features in the tree.
- The tree does not store an order for sketches no feature uses. They follow the features
  in creation order. A sketch made while the bar is up is shown above the bar, but after
  Roll to End it moves back after the later features. SolidWorks keeps it where it was
  made.
- Datums and curves are listed before the modeling features (SP-A ordering), so rolling
  back to a datum also rolls back every modeling feature.
