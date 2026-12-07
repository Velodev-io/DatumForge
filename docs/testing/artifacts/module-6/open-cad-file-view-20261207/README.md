# Opened STEP/IGES files are framed in the Isometric view (7 December 2026)

Branch `review/cm5-e2-with-open-cad-files-20261206` (CM5-E2 head plus the two
exchange/open commits). macOS debug build, Qt offscreen session.

## Report

After **Open project** on `Crankshaft.step` the user saw a flat obround with one
circle instead of the crankshaft they had modeled. The import was complete (one
solid, 20 faces, 66 x 50 x 130 mm): the camera was looking straight down the
130 mm shaft axis (Front view), so every feature behind the first web was hidden.

## Cause

The sketch canvas overlay is a child of the 3D viewport and is not hidden until a
Part is installed. Its resize event at window start emitted `cameraChanged`, and
`MainWindow::syncSketchCamera` locked the 3D camera Normal To the canvas's default
Front plane although no sketch was being edited. The first Part therefore opened
in Front instead of the viewport's Isometric default.

## Change

- `syncSketchCamera` acts only while a sketch is being edited
  (`sketchPanel->active()`).
- A STEP/IGES file opened from File > Open is shown with the Isometric standard
  view and fitted when its first display mesh arrives, whatever the previous
  document's camera was. A failed or canceled import clears the request.

## Evidence

- `red-check.txt`: `module6.open_cad_file` with the new camera assertions and
  without the desktop change fails at the first `wait(isometric)`.
- `ctest-module6.txt`: Module 6 4/4 after the change and formatting.
- Full enabled CTest before formatting-only reflow of the test file: 133/133,
  `harness.deliberate_failure` Disabled.
- `format.txt`: pinned clang-format check.
- `open-cad-file-isometric.png`: viewport after the test's first open (box fixture).
- `crankshaft-before-front.png`, `crankshaft-isometric.png`: the user's local
  `Crankshaft.step` (not committed) through the same flow, default camera before
  the change and the Isometric view. Captured with a temporary probe that was
  removed.

## Not run

Native macOS picker and physical input, Windows/Linux, the scale matrix,
analyzers and clean reproduction. Blocked gates 6.1b/6.4c/7.4c are unchanged.
