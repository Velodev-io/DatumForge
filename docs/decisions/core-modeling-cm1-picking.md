# CM1 — Picking relation members on the canvas and conversion sources in the viewport

11 December 2026. Branch `review/cm1-b-picking-20261211`, from `main` at `1120cc5`
(after pull request #15 merged). Preserve the deferred gates 6.1b/6.4c/7.4c, worker
ownership of exact geometry and the physical 8 GB baseline.

## Problem

Relations to converted (projected) members and Convert Entities sources worked, but they
could only be chosen from lists:

- **Sketch canvas.** A click selected one entity. A relation with two or more members had
  to be made by Ctrl/Shift-selecting rows in the PropertyManager entity list. The 3D
  sketch overlay is the same `SketchView` widget, so it had the same limit.
- **3D viewport.** The selection filter offered Face, Edge, Body, Component and Datum, one
  pick at a time. There was no vertex pick and no way to collect several edges.
- **Convert Entities.** Sources were chosen in the Support editor: an object and role in a
  combo box, then Inspect, then a candidate chosen from a list of descriptions. The
  graphics area played no part.

## Decision

**1. Canvas multi-selection (SOLIDWORKS behaviour).** In Select / drag, a click with
Ctrl, Cmd or Shift on an entity emits `SketchView::selectionToggled(id)`.
`SketchPanel::toggleEntity` flips that entity's row in the entity list. The list's
existing change handler then appends the id to `relationSelectionOrder` or removes it.
Canvas picks and list picks therefore share one selection, in click order, and the
relation list offers the same relations for it. A modifier click on empty space does
nothing. A plain click on an entity selects only that entity, and a plain click on empty
space clears the selection, as before. Converted, read-only members can be picked like
drawn ones. `SketchView::setSelectedIds` highlights the whole selection in both the 2D
canvas and the spatial (3D sketch) drawing.

The click order is the operand order. The Curve tangent contact parameters A and B
belong to the first and second picked curve. For **Tangent**, the stored relation keeps
a line first. A circle or arc picked before the line is now swapped in
`relationOperands`, as Coincident and Midpoint already were. Before this change, that
click order made the relation list refuse Tangent. List picks were not affected, because
list order is entity order.

**2. Viewport picks for Convert Entities (preselection).** The selection filter gains
**Vertex**. A Ctrl, Cmd or Shift click on an edge (Edge filter) or an edge end (Vertex
filter) emits `Viewport::selectionToggled`, and `MainWindow` adds the pick to the
viewport's pick list. A second modifier click on the same edge or vertex removes it.
There are at most 32 picks. A plain click replaces the picks with the clicked edge or
vertex, or clears them for any other pick. The picks are drawn over the model: a whole
edge, all of its display segments, or a small cross at a vertex. A rebuild drops picks
whose edge or vertex is no longer displayed.

Reference Geometry > **Edit supports** then opens the Support editor in Convert Entities
with the picks as sources. This is preselection, as when an edge is selected before
Convert Entities in SOLIDWORKS. The Support editor is a window-modal dialog, so the
viewport cannot be clicked while it is open. When a conversion is applied, the picks are
used up and cleared.

**3. Exact references come from the worker, not the display.** The UI does no exact
geometry:

- An edge pick carries the display mesh id `<body>/edge/<token>/segment/<i>`. Its
  `edge/<token>` part is the worker's topology token for that edge.
- A vertex pick names its body and displayed position, `<body>/vertex/x,y,z` in mm, to 4
  decimals. The UI cannot compute a vertex token.
- The Support editor sends one `ModelingInputs` request. From the reply:
  - `bodies` maps each body to its producing feature, the source object;
  - an edge becomes `{object, Edge, edge/<token>}`, accepted only if that exact
    reference is in `references`;
  - a vertex becomes the single `Vertex` reference of that object in `geometry` whose
    exact origin is within 0.01 mm of the displayed point.
- A pick that is malformed, or that matches nothing or more than one vertex, is not
  added. The status counts
  it as no longer in the model.
- The sources go through the existing Preview and Apply, which the worker resolves and
  converts as before.

## Not done (recorded open)

- **Converting by picking a model edge while editing a sketch.** In sketch editing, the
  overlay `SketchView` receives the clicks, so it would need routing of clicks the
  overlay does not use to the viewport, plus a sketch-mode Convert Entities command.
  That is more than this change. Today, convert from the picks with Edit supports, and
  choose the target sketch there.
- Face picks as conversion sources (a face's edges) and silhouette edges.
- The Windows and Linux desktop sessions: the viewport picking test needs a native
  graphics session, and only the available Mac was run.

## Consequences

- No protocol, worker or persistence change. Documents are unchanged.
- `cm1.picking_native` exercises both paths with real clicks at projected positions:
  - the canvas relations, at every session and offscreen in CI;
  - the viewport conversion, in native sessions only. Offscreen, the 3D view has no
    OpenGL context and picks nothing, so CI runs skip that slot.
