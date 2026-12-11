# CM2 — Native controls for the sketch editing operations

11 December 2026. Branch `review/cm2-a-native-controls-20261211`, from `main` at `fd6fa3a`
(after pull request #18 merged). Preserve the deferred gates 6.1b/6.4c/7.4c, worker
ownership of exact geometry and the physical 8 GB baseline.

## Problem

The worker's `PreviewSketchEdit` already implements every CM2 operation: the straight-line
Trim Entities methods, Power trim, Corner, Sketch Fillet, Sketch Chamfer (three methods),
Offset Entities (chain, reverse, bidirectional, caps, base construction), Mirror and
Dynamic Mirror, Linear and Circular Sketch Pattern, and Move, Copy, Rotate and Scale. The
[scoped repair](../testing/core-modeling-cm2-editing-repair.md) verified them in the engine
and the store. The desktop only offered the first of them. The Trim / extend tool's
PropertyManager listed five straight-line methods. Everything else could only be reached
by sending a request to the worker.

## Decision

**1. One sketch-edit PropertyManager, driven by the operation.** The Trim / extend
PropertyManager already did the hard parts. It sends a bounded worker preview, checks
that the draft has not changed when the answer arrives, lists the constraints the edit
would remove, requires consent before Apply, and applies to the draft with draft undo. It
is now the PropertyManager for every operation. `SketchPanel::beginEditOperation(family,
mode)` opens it for a family (Fillet, Offset, Mirror, Pattern or Move) with that family's
methods in the Method list. `layoutSketchEdit` shows only the rows the method sends, with
SOLIDWORKS-style labels. `sketchEditRequest` builds the worker request from the visible
rows. Lengths are typed in the document unit and angles in degrees. Both are converted to
SI when the request is built. The UI holds no exact geometry. Candidates come from the
worker and are displayed as received.

| Command (Sketch tab) | Methods | Options |
| --- | --- | --- |
| Fillet flyout: Sketch Fillet, Sketch Chamfer | Fillet; Chamfer | Radius, Equal radius to an existing arc; Chamfer type (Equal distance, Unequal distance, Angle distance) with Distance, Distance 1/2 or Distance 1 and Angle |
| Offset Entities | Offset entities | Distance, Reverse direction, Bidirectional, Cap ends (None, Line, Arc; bidirectional only), Make base construction; further picks form the chain |
| Mirror flyout: Mirror Entities, Dynamic Mirror | Mirror; Dynamic mirror | Mirror about (any line), Keep original (copy) |
| Pattern flyout: Linear, Circular Sketch Pattern | Linear pattern; Circular pattern | Instances, spacing and angle in two directions; Center, Instances, Total angle, Equal spacing, Angle between instances |
| Move flyout: Move, Copy, Rotate, Scale Entities | Move; Copy; Rotate; Scale | Delta X/Y; Center and Angle; Base point and Scale factor; Keep original (copy) |
| Trim / extend (unchanged tool) | the five line methods, Power trim, Corner | Boundaries; canvas picks; Corner takes a second pick |

**2. Selection comes from the canvas, in click order.** The operation reads CM1-B's
`relationSelectionOrder` when it opens and again whenever the selection changes while no
preview is pending. The first pick is the source (or the first of the entities). The
remaining picks are the boundaries, the chain or the other entities. Mirror takes a
selected centerline, or otherwise the last selected line, as the line to mirror about.
The source combo box and the list in the PropertyManager show the result and can still
be changed by hand. Fillet accepts a corner point as its source.

**3. Corner takes two canvas picks.** In Trim / extend with Corner, the first canvas click
marks the part of the first curve to keep. The second click marks the part of the second
curve and previews.

**4. Sketch tab layout.** The editing commands form one group after Smart Dimension:
Fillet/Chamfer, Offset, Mirror/Dynamic Mirror, Linear/Circular Pattern and
Move/Copy/Rotate/Scale. Four of them are flyouts (`QToolButton::MenuButtonPopup`), so the
group has five buttons. They use short labels on the tab (`QAction::iconText`). Menus and
tooltips keep the full command names. Ordinate and Path Length are already in the Smart
Dimension flyout, as in SOLIDWORKS. Their separate Sketch tab buttons were removed to make
room. Both commands stay in that flyout and in Tools > Dimensions. At 1280 × 800, Smart
Dimension stays visible (module4.workspace checks this). Pattern and Move need about
1510 px of tab width. Below that they move into the toolbar's overflow (») with the
commands that were already there (Fully Define, Delete, Grid snap, Finish Sketch). Every
operation is also in Tools > Sketch Tools.

**5. Defaults.** Mirror opens with Keep original checked, as SOLIDWORKS does. Rotate and
Scale open with it cleared. Circular pattern has its own Total angle field (default 360°),
so it does not share Chamfer's 45° angle. The commands are disabled outside 2D sketch
editing, with the reason "Edit a 2D sketch".

## Not offered, and why

- **Instances to Skip** (linear and circular patterns). The worker's pattern request has
  no skip list. Adding one needs an engine change with its own persistence and lineage
  work. That is left for CM2-B or a later engine task.
- **Fillet "Keep constrained corners".** The worker has no such option. Shared radius is
  offered as "Equal radius to an existing arc", which is what the engine implements.
- **Stretch Entities, Convert Entities and Intersection Curve** are not CM2 register rows.
  Convert Entities is CM1's Support editor workflow.
- **Editing a pattern's count or spacing after it is applied.** The UI has no command to
  reopen an applied pattern for editing, so register row CM-069 is covered only at
  creation.

## Consequences

- No worker, wire or storage change. The requests are the ones the engine already
  validates, so the repair's engine and store tests still cover the geometry.
- `cm2.editing_native` drives each operation family from the Sketch tab, or from Tools >
  Sketch Tools where the tab overflows. It selects geometry with real canvas clicks and
  checks the finished sketches exactly. Grid snap keeps drawn points on whole
  millimetres. The test also undoes and redoes each edit and saves and reopens the file.
- Course-corpus replay and per-variant acceptance for the CM2 rows are left for CM2-B.
