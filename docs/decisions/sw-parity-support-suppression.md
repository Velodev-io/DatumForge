# SP-Q — Suppress for sketches, curves and datums

5 December 2026. Seventh item of stage 1 of the user's completion request ("close
everything … do everything one by one"). It closes the open item "Suppress for curves,
datums and sketches" from SP-I, SP-J and SP-K. Branch `review/sw-parity-q-20261205` is
stacked on SP-P. Preserve deferred 6.1b/6.4c/7.4c, native worker ownership and the
physical 8 GB baseline. Commit and push the verified scope; no force-push.

## Problem

Only features could be suppressed. In SolidWorks a sketch, 3D sketch, curve, reference
plane or axis can be suppressed as well. Its children go with it, and Unsuppress brings
back the parents it needs. Here the right-click menu of those rows had no Suppress.

## Behaviour

The menu of a sketch, 3D sketch, curve, plane or axis row now offers:

- **Suppress** when the row is active;
- **Unsuppress** and **Unsuppress with Dependents** when it is suppressed.

These act at once, as for features:

- **Suppress** also suppresses every child:
  - sketches attached to a suppressed plane;
  - planes placed on a suppressed plane or curve;
  - curves built from a suppressed sketch;
  - features using a suppressed sketch, and the features that depend on those (SP-J).
- **Unsuppress** also unsuppresses the suppressed parents the item needs. Its children
  stay suppressed.
- **Unsuppress with Dependents** also unsuppresses the children.

Suppress and Unsuppress on a modeling feature use the same rules, so a feature's
children that are curves or 3D sketches on its faces are suppressed with it. Before SP-Q
those children stayed active, so the worker could refuse the suppress.

A suppressed row is grey with "(suppressed)" in its tooltip. While it is suppressed:

- it is not rebuilt;
- a suppressed sketch is not drawn and has no Hide/Show or Normal To;
- a suppressed plane or axis is not drawn;
- Edit Sketch and Edit Feature are disabled, and double-click asks to unsuppress first.

Each change is one `SetModelSupports` command, so Undo and Redo restore it.

## Storage

The part's support model may carry `suppressed`, a list of ids. The ids name sketches,
3D sketches, derived curves and datum definitions.

- The list is written only when it is not empty, so older files are unchanged.
- A datum output stands for its datum, so suppressing one plane of an offset pattern
  suppresses the pattern. Convert Entities outputs belong to their sketch.
- An id that is not such a support, or a repeated id, is refused.
- Removing a support (for example deleting a feature with its absorbed sketch) removes
  it from the list.
- Files that use the list need reader rank 18 (`;support-suppression=1`). An older
  manifest is refused on open.

The worker skips suppressed supports while rebuilding: sketches, 3D sketches, curves,
datum outputs and the conversions of a suppressed sketch. Anything still using one of
them fails to resolve, so the edit is refused and the part is unchanged.

## How parents and children are found

`model::suppressPart` and `model::unsuppressPart` work on the stored definitions:

- The support graph (`SupportDefinition::nodes`) gives each support's references.
- Each modeling intent's graph node gives the supports and features it uses.
- Between modeling features, `features::suppressIntents` and `unsuppressIntents` decide,
  as in SP-J. A suppressed modifying feature passes its body through.

A support that uses a feature suppressed in this edit is suppressed too, as in SolidWorks.
A support next to a feature that was already suppressed rebuilt before and is left alone.

## Not done

- Legacy history features (Module 5) are not suppressed with a sketch they use. The worker
  refuses that suppress and the "Rebuild error" message explains it. Those features are
  suppressed first from their own rows (SP-P).
- In a part kept as a legacy history only (history features and no model supports), the
  support rows offer Suppress disabled. Suppressing would move the part to the support
  model, where the history panel cannot commit (an existing restriction).
- The store test covers the feature-to-curve cascade only on definitions. Building a real
  curve on a feature's faces needs accepted face tokens; that path is not covered by a
  rebuild test.
- Rolling back sketches, datums and curves (the next item) is still open. (Closed by SP-R,
  [sw-parity-support-rollback.md](sw-parity-support-rollback.md).)
